# SynthMinder and the drive: the mailbox at cylinder 82

**Status: built in 0.25.0-dev.1 (an empty drive and the quiet trip back in dev.2), host-tested (`firmware/test/native/test_mailbox.cpp`); not yet tried on a PC.**

[SynthMinder](https://github.com/MaverickUK/SynthMinder) is a DOS program that shows and changes how the IDE Synth Bay and the HDD Synth are set up. This page is the reference for how it talks to the FDD Synth Duo.

## Why a mailbox

An IDE drive takes commands, so SynthMinder talks to the Bay with one of its own (ATA command 8Dh). The floppy cable carries none: the PC's controller holds the commands, and the cable carries only pulses and levels. What does reach the drive is **sector data**. The drive already decodes the PC's writes to update its images, and builds the read data itself, so the two exchange sectors.

## Where: cylinder 82

The mailbox is **cylinder 82, head 0**: past the last cylinder of an 80-track disk (79), inside the head's travel (83), and on whichever drive the Duo serves. With two drives (`drive=a,b`) each has one. `MailboxSource` (`firmware/src/mailbox.*`) sits between each drive's `DiskSlot` and its loader and writer: it serves cylinder 82 itself and never passes it to the image, so the user's disk is never touched.

- The track is laid out as the disk's own tracks, at the disk's data rate: the rate the BIOS has set the controller to for the disk in.
- With the head at cylinder 82, the drive never reports write-protect, so SynthMinder can write whatever disk is in. Everywhere else, a protected disk stays protected.
- Cylinders between the disk's end and 82 behave as before: blank, and writes there dropped.
- **Which disks have one:** IBM MFM, 80 tracks or fewer, single-stepped, at least 9 sectors of 512 bytes numbered from 1. That covers 720 KB, 1.2 MB, 1.44 MB and 1.68 MB DMF disks and the welcome disk. Flux images (HFE), Amiga disks, FM and 40-track disks have none.
- **With no disk in**, at cylinder 82 the drive spins, streams the mailbox's track (as the last disk's format) and takes writes as if a disk were in, and doesn't report the disk change there. On every other cylinder it's empty, so DOS never sees a disk arrive. Not while a swap is under way. **Through the BIOS this isn't enough** (the Evesham, 18 Nov 2026): it recalibrates before every read on a drive whose disk it hasn't recognised, and reads at cylinder 0, where an empty drive has nothing, so it reports the drive not ready even with the head sent to 82 first. Until SynthMinder does the exchange with the floppy controller and DMA itself, the drive needs a disk in to be found. (From 0.25.0-dev.4 a step clears DISK CHANGE with the drive empty too, which a BIOS that seeks without recalibrating would need.)

## Finding the drive

Before its first request SynthMinder only **reads**: sectors 5-9 of cylinder 82 hold `$FDK,1,HELLO,OK,` with sequence 0 from power-on. A real drive's disk has no track 82, so the read fails (sector not found), and SynthMinder never writes to a drive that isn't a Duo.

## An exchange

1. SynthMinder writes the request to **sector 1** (INT 13h, AH=03h; CH=82, CL=1, DH=0).
2. The drive decodes the write as it decodes any other. It answers at once (`firmware/src/duo_commands.*`), and the reply goes into **sectors 5-9** of the same track, with the request's sequence number. It's all done in the write's finish, which re-encodes the head.
3. SynthMinder reads **sectors 5-9** (AH=02h; CL=5, AL=5). If they still carry the previous sequence number, the drive hadn't answered yet: it reads them again on the next revolution.

Sector 5 is four sector slots after sector 1: 44 ms at 500 kbit/s, 89 at 250. The write's decode and the head's re-encode take about 4 and 3 ms on the board, so the reply is there on the first revolution (`test_mailbox_reply_on_the_first_revolution`).

- **The time an exchange takes:** the seek out to 82 (about 0.25 s from cylinder 0, at 3 ms a step), the write (up to a revolution, 200 ms at 300 rpm, waiting for sector 1), and the read (about 100 ms). Add 0.5 s if the motor was off. So SynthMinder asks when it opens its Floppy tab and after each change, never on a timer.
- **The same request written twice** (a retry after an error) is answered once: its reply stays, and it isn't run again.
- **A stray write to cylinder 82** (a disk tool writing every cylinder) is ignored: anything that isn't an SMND request in sector 1 is counted (`s`: the third number of `mailbox0=`) and dropped.

## The sector

Both ways, 512 bytes: the same as SynthMinder's IDE command (its `docs/protocol.md`).

| Offset | Size | |
|---|---|---|
| 0 | 4 | `SMND` |
| 4 | 1 | protocol version: `1` |
| 5 | 1 | flags: bit 0 *more* (the reply continues in the next sector) |
| 6 | 2 | sequence number, little-endian: SynthMinder counts its requests; the reply carries its request's |
| 8 | 2 | text length in this sector, little-endian, up to 496 |
| 10 | 6 | zero |
| 16 | 496 | text: sentences, each ending in a line feed. A sentence is never split between sectors |

A request holds one sentence. A reply has up to five sectors (2,480 bytes of text). Every sector of the reply carries the sequence number, and all but the last used have *more* set.

## The sentences

Each is a sentence in the HDD Synth's format: `$BODY*CS`, with CS the XOR of BODY's characters as two hex digits (`firmware/src/sentence.h`). `$FDQ` asks and `$FDC` changes. The letters A and B are the PC's names for the drives, as `drive` in FDDSYNTH.CFG sets them.

| Request | Reply |
|---|---|
| `FDQ,1,STATUS` | one `$FDV,1,<key>,<value>` per value (below) |
| `FDQ,1,FILES[,<from>]` | `$FDF,1,<index>,<count>,<name>,<KB>,<kind>,<beside>,<cover tag>,<info tag>` for each image on the card, from `<from>` (0 if left out), as many as fit; SynthMinder asks again from the next. Kind: `I` a sector image, `H` a flux image (HFE), `A` an Amiga disk. Beside (from 0.25.0-dev.12): `C` if the card has the image's cover, `M` its info, `CM` both, `-` neither (below); each tag is that file's size and FAT modify stamp in hex, `<size>.<stamp>`, or `-`, so a page can tell a changed file from one it has kept. From past the end: `$FDF,1,<count>,<count>,-,0,-` |
| `FDQ,1,INFO,<name>` | `$FDI,1,<key>,<value>` for each `key=value` line of the image's info, then `$FDK,1,INFO,OK,`. Keys in lower case; values %-escaped (below); a value too long for one sentence comes in several with the same key, to be joined. SynthWifi's link only |
| `FDQ,1,COVER,<name>,<offset>` | `$FDB,1,<offset>,<size>,<base64>` for each 96 bytes of the image's cover from `<offset>`, as many as fit (about 1.1 KB), then `$FDK,1,COVER,OK,`; asked again from where the last ended until `<size>`. From past the end: `$FDB,1,<size>,<size>,`. SynthWifi's link only |
| `FDQ,1,PACKS` | `$FDP,1,<index>,<count>,<name>` for each sample pack |
| `FDQ,1,SETTINGS` | `$FDS,1,<key>,<next>,<now>` for each setting SET changes: `drive`, `device0`, `device1` (not `interface` or `cable`: set wrong from the PC, they would lose it the drive). `<next>` is FDDSYNTH.CFG's (from the next power-on), `<now>` what the drive runs with; `-` for none |
| `FDC,1,INSERT,<A\|B>,<name>` | `$FDK,1,INSERT,OK,`: the disk goes into that drive, as from the front panel (any case) |
| `FDC,1,EJECT,<A\|B>` | `$FDK,1,EJECT,OK,` |
| `FDC,1,PACK,<index>` | `$FDK,1,PACK,OK,`: loaded once the drive is idle |
| `FDC,1,VOL,<0-100>` | `$FDK,1,VOL,OK,` |
| `FDC,1,PREVIEW` | `$FDK,1,PREVIEW,OK,`, and the speaker plays the pack's sounds for a few seconds: the spin-up, clicks, seeks and a knock at the stop while it spins, the spin-down, over within 5 s (`sound_test::PREVIEW`; from 0.25.0-dev.17). `ERR,busy` while a drive is in use or its motor on, a preview plays or a pack loads; `ERR,nopack` with none loaded |
| `FDC,1,SET,<key>,<value>` | `$FDK,1,SET,OK,`: into FDDSYNTH.CFG once the drive is idle, from the next power-on. The value may hold commas (`drive`'s `a,b`): the fields after the key are joined again. `-` clears `device0` or `device1` (the drive then starts with the last disk in) |
| `FDC,1,PUT,<name>,<size>,<new\|over>[,<stamp>]` | `$FDK,1,PUT,OK,`: a file for the card follows (below). SynthWifi's link only, as are the next two |
| `FDC,1,DATA,<offset>,<base64>` | `$FDK,1,DATA,OK,<arrived>`: the next piece of it, up to 768 bytes; `<arrived>` is how much has come in all |
| `FDC,1,END,<CRC-32>` | `$FDK,1,END,OK,`: that was all of it; it's checked, and takes its name on the card |

**An image's cover and info** (from 0.25.0-dev.12) sit beside it on the card with its name less the extension: `ROBOCOD.ADF`'s cover is `ROBOCOD.PNG` (square, 256 by 256 or so; it crosses the link once, then the browser keeps it: 20-30 KB takes well under a second from 0.25.0-dev.13, a few seconds before), its info `ROBOCOD.TXT`, lines of `key=value` as FDDSYNTH.CFG's (`#` or `;` starts a comment), such as:

```
title=James Pond 2: Robocod
description=Fish agent James Pond infiltrates Santa's toy factory.
publisher=Millennium
year=1991
platform=Amiga
disk=1 of 1
```

SynthWifi's pages show the title for the name, the cover for the drawn disk, and every key in the disk's panel; any key is kept. Images that share a name less the extension (`GEN1440.IMG`, `GEN1440.HFE`) share them. The card's root is scanned for them at power-on (`ImageList::addBeside`). INFO reads up to 1.5 KB of the file. Its values are %-escaped: `%2C` for `,`, `%2A` `*`, `%24` `$`, `%25` `%`, and controls and every byte past ASCII as `%XX` (UTF-8 stays whole when a value is split). Both read the card, so they're answered only on SynthWifi's link (through the mailbox: `ERR,link`, the PC's write being under way) and only with the drives idle (`ERR,busy`: SynthWifi asks again). `ERR,notfound`: no such image; `ERR,none`: it has no such file.

**A file for the card** (from 0.25.0-dev.19): SynthWifi's pages add an image, replace one, or change its cover or info by sending the file: PUT with its name and size, DATA a piece at a time in order, then END with its CRC-32 in hex (PNG's and ZIP's). The code is `firmware/src/duo_upload.*` (host-tested in `test_upload.cpp`) and `sd_image.cpp`'s `CardStore`.

- **What it takes:** an image (`.IMG`, `.IMA`, `.DSK`, `.ADF`, `.HFE`, up to 8 MB), or the `.PNG` (up to 256 KB) or `.TXT` (up to 1.5 KB, INFO's limit) of an image on the card. Nothing else, so never FDDSYNTH.CFG or IMG.CFG. The name: up to 63 printable ASCII characters, none of `\ / : * ? " < > | , $`.
- **`new` or `over`:** `new` is refused if the name is taken (`exists`), so a page can ask first; `over` may replace it. Never the image a drive has open (`inuse`), nor a file marked read-only (`readonly`).
- **Safe to cut short:** the pieces go to `UPLOAD.TMP`, and only a whole file with the right CRC takes its name. One being replaced steps aside as `REPLACED.TMP` while the new one is renamed: after a power cut in that moment, one or both of those hold the files. A PUT gives up an upload that never ended.
- **Repeats:** a DATA or END whose reply SynthWifi didn't hear may be sent again; it's acknowledged, not done twice.
- **Only with the drives idle**, as INFO and COVER are: otherwise `ERR,busy`, with nothing lost, and SynthWifi sends the piece again. So an upload waits while the PC uses a drive.
- **`<stamp>`** is the browser's date and time as FAT keeps them, in hex (date << 16 | time): the board has no clock, and FILES's tags tell a changed cover by it.
- The list follows at once, with no restart, and SynthWifi is told `$FDE,1,files,changed`.

Reasons a file is refused: PUT's `name`, `size`, `exists`, `inuse`, `readonly`, `format` (not a size the drive knows, from IMG.CFG or its own table), `noimage` (a cover or info with no image), `many` (the list holds 64), `card`; DATA's `nofile` (no PUT before it), `offset`, `size`, `base64`, `full` (the card is), `card`; END's `nofile`, `short`, `crc`, `format` (not an HFE), `card`.

STATUS's keys: `firmware`, `drives` (`A`, `AB`), `mailbox` (the drive the request came through, or `link` from SynthWifi), `volume`, `pack` and `pack_index`, then for each drive by its letter (`a_`, `b_`): `disk` (the image, `welcome`, `generated`, or `-` for none), and with a disk in, `kb`, `format` (e.g. `1440 KB MFM 300 rpm`), `cylinder`, `motor` and `protect` (`on`/`off`).

**Errors:** a change that wasn't done answers `$FDK,1,<what>,ERR,<reason>`:
- `notfound`: no image of that name;
- `nodrive`: no drive with that letter;
- `busy`: a swap is under way;
- `empty`: nothing to eject;
- `range`: the pack or volume is out of range;
- `key`: not a setting SET changes;
- `value`: a value the setting doesn't take;
- `card`: no card to save it to.

A request that isn't a sentence, or not version 1: `$FDK,1,REQUEST,ERR,invalid`. One the drive doesn't know: `$FDK,1,<its first word>,ERR,unknown`. Values never contain `,`, `*` or `$`: they become `_`.

**On the drive, as from its own controls:** a change from SynthWifi or SynthMinder shows on the OLED as the panel's own would: VOL opens the volume overlay, INSERT the swap screen (for the drive it swaps), PACK the sounds screen as the pack loads (`ui::Model::remoteVolume`, `remoteSwap`, `remotePack`). Not over the logo, nor over a list someone has open on the panel. An insert or eject sounds as one from the panel does, with the pack's `insert` and `eject` (TeacUSB has neither: a USB drive has no eject mechanism to record).

**Swapping the drive the request came through:** the reply must still be read from it, so the swap waits until the head leaves cylinder 82 (SynthMinder seeks back to cylinder 0 after a change), or 1.5 s. Then the drive ejects and inserts as usual, and DOS sees the disk change.

## SynthWifi's link: the same sentences on a UART

[SynthWifi](https://github.com/MaverickUK/SynthWifiPrototype), a XIAO ESP32C3 on Wi-Fi, sends these same sentences on a UART, so its pages at http://synthwifi.local show and change the drive as SynthMinder does (its `docs/link.md`). From 0.25.0-dev.9 the drive answers them there with the same code (`firmware/src/duo_link.*`, host-tested in `test_mailbox.cpp`):

- **The wires (rev C):** UART1 on the spare header J14: pin 5, GPIO 40 (TX), to the XIAO's D3 (GPIO 5); pin 6, GPIO 41 (RX), to its D2 (GPIO 4); pin 1, 3V3, and pin 2, GND, power it. 1,000,000 baud, 8N1 (115200 before 0.25.0-dev.13: SynthWifi 0.5.0 tries 1 Mbaud, then 115200).
- **A line** is a request ending in LF (a CR before it ignored), up to 1,100 characters (160 before 0.25.0-dev.19). One that isn't a sentence with the right checksum is ignored, with no reply (`s`: the second number of `link=`).
- **The reply** is the mailbox's, each sentence ending in CR LF, sent back to back. No sector limit: FILES sends every image (up to 4 KB of reply).
- **STATUS's `mailbox`** is `link`, and an INSERT or EJECT starts at once: the request came through no drive, so there's no reply to wait for the PC to read.
- **Changes, announced (from 0.25.0-dev.10):** once SynthWifi has sent a request, every 250 ms the drive compares STATUS's values with the last and sends each that changed, unasked: `$FDE,1,<key>,<value>` (`-` for a key that went, such as `a_format` at an eject), and `$FDE,1,settings,changed` when SETTINGS's reply changes, and `$FDE,1,files,changed` when a file has been put on the card. As soon as it runs, before any request, it sends `$FDE,1,started,<firmware>` once (from 0.25.0-dev.16): a page left open knows nothing of the restart, and asks for everything again, since the drives, the disks and the settings may differ. So the pages follow the encoder, the panel and the PC as they happen. Never inside a reply: they wait until it has gone, and a request waits for them (`Link::watch`; `s`: the third number of `link=`).
- **Core 0 never waits on it:** each pass of the main loop takes what arrived and tops up the UART's FIFO, so a long reply goes out over many passes, with the audio serviced between.

## To settle on a PC

- **BIOSes that check the cylinder.** Most pass a cylinder past the disk's end straight to the controller; some may check it against their drive table and refuse. SynthMinder would then need to program the controller itself (ports 3F0h-3F7h, DMA channel 2).
- **An empty drive:** the Evesham's BIOS won't read it (see above). SynthMinder's exchange through the controller and DMA, without the BIOS, would lift that.
- **The seek's sound.** The trip back from 82 is silent (a run of steps starting there makes no sound). The trip out is heard: until it ends, it's like any other seek.
