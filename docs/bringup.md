# Bring-up checklist

Hardware day, in order. Each step either passes or tells you what to fix before the next one. The wiring itself is in [wiring.md](wiring.md).

Steps 1–4 are for rev B, the BB48R on its carrier. For rev C, the integrated board, start with [Rev C](#rev-c-the-integrated-board), then carry on from step 5.

The parts are in [parts.md](parts.md). You'll need: a multimeter with a continuity beeper, the Mac, the Feather RP2040 with its Floppy FeatherWing, a **BB48R** (the BB48 with PSRAM and the microSD slot; a plain BB48 doesn't match the pin map), and ideally the reference floppy drive with a 5 V 2 A supply.

## 1. Before any power

- [ ] **Header orientation.** Check that the BB48R's silkscreen matches the wiring table: USB-C at the top, GPIO 0–23 on the EXT1 row.
- [ ] **IDC helper strips.** Check with the meter that floppy pins 1 and 2 are **not** connected to each other; nor are any other neighbouring pins. Each header pin needs its own strip.
- [ ] **Continuity, end to end.** For each row of the wiring table, beep from the floppy header pin to its GPIO pin (inputs) or to the SN7407 output pin (outputs). Tick it off as you go.
- [ ] **Pull-ups.** The 10 kΩ network is in its socket, and each input pin reads about 10 kΩ to +3.3 V (EXT1-1).
- [ ] **Grounds.** Check that every odd floppy pin you wired beeps to BB48 GND, and that SN7407 pin 7 does too.
- [ ] **SN7407 power.** Pin 14 beeps to VBUS (EXT2-1), not to +3.3 V.
- [ ] **The board's own pins stay free.** Nothing is soldered to EXT1-12 to 15 (GPIO 8–11, the PSRAM and SD slot) or EXT2-4 (GPIO 24).
- [ ] **No power across.** Check that BB48 +3.3 V, VBUS and VSYS do **not** beep to any floppy pin.

## 2. First power: BB48 only, floppy cable unplugged

- [ ] Plug the BB48 into the Mac and flash the listen build: `pio run -t upload`.
- [ ] Open the console: `pio device monitor`. Type `h`; it should answer `READY FDDSynthDuo 0.1.0 slice0`.
- [ ] **Solder-bridge test.** Type `x`, then `Y`. With the cable unplugged, every pin should read high on its pull-up, and pulling each one low should move no other pin.
  - `SHORTTEST OK 15 pins`: no solder bridges.
  - `SHORT GPIO17 (DIR) GPIO18 (STEP)`: those two are bridged. Fix it, then run the test again.
  - `STUCK GPIO5 (TRK00) low`: that pin is shorted to ground.
  - The test can't see a bridge to GPIO 8–11 (the board's PSRAM and SD pins): check EXT1-11/12 and EXT1-15/16 by eye.
  - The board reboots when the test finishes.
- [ ] **SN7407 outputs released.** With the meter, the SN7407 outputs (pins 2, 4, 6, 8, 10) should read open: no continuity to GND while the board is running.

## 3. Set up the host on its own

- [ ] Install the tools: `cd firmware/host && python3 -m venv .venv && .venv/bin/pip install -r requirements.txt`.
- [ ] Flash the Feather RP2040 with Adafruit's Greaseweazle-compatible UF2 (from the FeatherWing guide, or built from Adafruit_Floppy's `examples/greaseweazle`): hold BOOT, click RESET, and copy the UF2 to the RPI-RP2 drive.
- [ ] Set the FeatherWing's write switch to **NoWr** until slice 5.
- [ ] Find its port (`ls /dev/cu.usbmodem*`), put it in `firmware/host/rig.env` as `FDDPRO_GW_DEVICE`, and check `.venv/bin/gw info --device <port>` answers. **Never run `gw update` on it**: that's for real Greaseweazles.
- [ ] **With the reference drive (recommended).** Connect the real drive and its own 5 V supply (not the FeatherWing's screw terminal). Insert a 1.44 MB disk and run `gw read --device <port> --drive A --format ibm.1440 ref.img`.
  - If this fails, the problem is the host setup or the cable, not the emulator.
  - Try `gw rpm` too: whether it works with this firmware is an open question.
- [ ] **Measure its idle output levels.** With nothing else on the cable, measure floppy pins 10–24 (even) and 32 to GND. Expect 5 V (the wing's level shifters), and note whether a line still reads 5 V through a 10 kΩ resistor to GND, which would mean push-pull. Either is fine with the 10 kΩ network; 1 kΩ only goes in for a real PC.
- [ ] Measure pins 8, 26, 28, 30 and 34 too: these are its inputs and should sit high on its own pull-ups.
- [ ] **Without the SN7407:** with the Feather powered and nothing on the cable, measure the resistance from each of pins 8, 26, 28, 30 and 34 to 5 V (or the current into a meter on its mA range from the pin to GND). 1 kΩ or more (5 mA or less) is fine for the direct builds ([wiring.md](wiring.md)); less, and wait for the SN7407.

## 4. Connect the host (power order)

- [ ] The BB48 is powered **first**: it stays on USB from now on.
- [ ] **Without the SN7407,** flash `PIO_ENV=bb48_direct` (and later `bb48_drive_direct`) before connecting the cable, and check that `h` answers `... slice0 direct`. Run the rig scripts with the same `PIO_ENV`.
- [ ] Plug the floppy cable into both ends (straight cable), then plug the Feather's USB into the Mac.
- [ ] Reset the host: `cd firmware/host && .venv/bin/python -m fddproto.gw_reset --device <port>` (not `gw reset`, which hangs on the Feather's firmware), then type `p` on the drive's console. Every input should be `OFF` (DENSEL may be either).
- [ ] From now on: **unplug the Feather before the BB48**.

## 5. Slice 0: listen to the host

- [ ] Check `firmware/host/rig.env` (from `firmware/host/rig.env.example`): `FDDPRO_GW_DEVICE` set, `FDDPRO_GW_DRIVE=A`.
- [ ] Run `firmware/scripts/rig.sh -m slice0 --save-reference`. It runs `gw seek`, `gw rpm` and both drive letters, and saves each trace and its summary to `firmware/host/reference/`. The Feather refuses drive B; the test notes that and carries on.
- [ ] Read the summaries. Things to look for:
  - **Drive A asserts pins 12 and 16** (DRVSB and MOTEB in the trace), as the source says.
  - **The search for track 0:** up to 100 steps out, then 20 in. Compare with `VirtualAdafruitFloppy` in `firmware/test/native/test_drive.cpp`, and fix the model if they differ.
  - **The step interval**, about 26 ms.
  - **No `DROP` lines**, and no lone steps outside a seek (noise on STEP).
- [ ] Commit the reference traces.

## 6. Reference measurements for slice 1 (logic analyser)

With the reference drive on the host and the logic analyser on the cable:
- [ ] The index pulse: its width, and its period at 300 RPM.
- [ ] TRK00: how soon after a step to cylinder 0 it asserts.
- [ ] RDATA: the pulse width of one flux transition.
- [ ] DSKCHG: its level after power-on, and what clears it.

Note the numbers in `docs/plan.md`, under the open questions.

## 7. Slice 1: the drive build

- [ ] Set `index_pulse_us` in `rotation::Config` to the width measured in step 6, if it differs from 2 ms.
- [ ] Run `PIO_ENV=bb48_drive firmware/scripts/rig.sh -m slice1`. The checks:
  - seeks to every cylinder and back, each agreeing with the drive's `cyl`;
  - 20 full sweeps;
  - TRK00 and WPT through `gw pin get`;
  - `gw rpm` within 0.1 of 300;
  - no index without a disk;
  - DSKCHG, if the host can read pin 34 (the Feather can't; the test skips).
- [ ] If your host reaches the drive on other pins, set `cable` and `drive` in `/FDDSYNTH.CFG` instead ([config.md](config.md)).

## 8. Slice 2: reading

- [ ] With no SD card in, the drive serves the welcome disk: `i` prints `IMAGE welcome 1440`. Read it, `gw read --format ibm.1440 welcome.img`, and check it on the Mac: `mtype -i welcome.img ::README.TXT` shows `firmware/welcome/README.TXT`.
- [ ] Run `PIO_ENV=bb48_drive NO_FLASH=1 firmware/scripts/rig.sh -m slice2`. It types `g` first, which swaps in the generated disk (card or not). The checks:
  - ten full `gw read`s of the generated disk, byte for byte;
  - 20 random single tracks;
  - every cylinder build within the 15 ms settle time;
  - 300 RPM still.
- [ ] Measure on the board, now that it exists: the `build_us` in `s` after a seek, and the RDATA pulse width with the logic analyser (375 ns expected at HD).
- [ ] If reads fail but slice 1 passed, capture flux with `gw read --raw flux.scp` and look at its histogram (`gw convert` or HxC). Peaks should be clean at 2, 3 and 4 µs.

## 9. Slice 3: images on the SD card

- [ ] Make the test images: `cd firmware/host && .venv/bin/python -m fddproto.make_images ~/fdd-images`. Set `FDDPRO_IMAGES=~/fdd-images` in `firmware/host/rig.env`.
- [ ] Format a card FAT32, copy **one** image to its root and put it in the BB48R's slot (the drive serves the first `.img` in name order).
  - Copy it onto a freshly formatted card, so its clusters are contiguous.
  - Try `GEN1440.IMG` first, then `RAND1440.IMG`, then `RAND720.IMG` (720 KB, the 250 kbit/s rate).
- [ ] Power the BB48 and type `i`: `IMAGE GEN1440.IMG 1440 contiguous=1`. The log should show `# cached 160/160 tracks in ... ms` (about 600 ms at 25 MHz).
- [ ] After a few seeks, `s` should show `cached=160/160`, `read_us_max` (from PSRAM) under 1000, and `card_read_us_max` (the card, while filling) around 3500. The settle-time tests assume those.
- [ ] Run `PIO_ENV=bb48_drive NO_FLASH=1 firmware/scripts/rig.sh -m slice3`. The checks:
  - three full reads byte for byte;
  - 20 random tracks;
  - the slowest read and encode, which must fit the settle time.

  The test prints the measured times. Compare them with the assumptions in `firmware/test/native/test_loader.cpp` (1 ms a read, 3.1 ms an encode: console `t` times both on the board), and update the assumptions if they're off.
- [ ] Repeat with each image, power-cycling between them.

## 10. Slice 4: sound events

- [ ] Run `PIO_ENV=bb48_drive NO_FLASH=1 firmware/scripts/rig.sh -m slice4`. The checks:
  - `gw rpm` gives `MOTOR_ON` then `MOTOR_OFF`;
  - a full seek's sounds account for all 79 steps, with no bumps;
  - one step is one `STEP`;
  - `d` twice gives `EJECT` then `INSERT`.
- [ ] Watch the `ACT` lines in `pio device monitor` while running `gw read`. With the Feather host, expect separate `STEP`s, since it steps every 26 ms.

## 11. Slice 5: writing

- [ ] Set the FeatherWing's write switch to **WR**.
- [ ] Copy a fresh test image to the card (not marked read-only). Type `i`: `writable=1`.
- [ ] Run `PIO_ENV=bb48_drive NO_FLASH=1 firmware/scripts/rig.sh -m slice5`. It writes random tracks with `gw write`, reads each back, checks one survives a seek away and back, and puts the originals back. `FDDPRO_WRITE_CYCLES=100` gives the plan's 100 cycles.
- [ ] Check `s`: `write_bad_crc=0`, `bursts_dropped=0`, `capture_overruns=0`, and `write_us_max` (the longest chunk of decoding, which should stay well under the 93 ms audio queue).
- [ ] **A card fault:** with a test image in, start a long `gw write`, and pull the card part way. Expect `# WRITE FAULT` on the console, `write_faults` counting, and the next `gw write` failing with write-protect. Put the card back, type `d` twice (eject, insert), and writes work again.
- [ ] **Power cycle:** write a track, unplug the BB48 (Feather first), plug it back and read the track: the card kept it.
- [ ] Afterwards, copy the image back to the Mac and compare it with the local copy: identical, since the tests restored every track.

## 12. Swapping images

- [ ] Copy all three test images to the card (`GEN1440.IMG`, `RAND1440.IMG`, `RAND720.IMG`).
- [ ] Type `]` and `i` a few times: the index moves round the list and back, and each swap prints `EJECT` and then `INSERT`.
- [ ] Run `PIO_ENV=bb48_drive NO_FLASH=1 firmware/scripts/rig.sh -m slice6 -k swap`. Each image reads as its local copy, including the 720 KB one at 250 kbit/s.
- [ ] **No eject mid-swap:** type `]` and at once `d` (or hold the action button, once the panel is wired). The console prints `# a swap is under way`, and the swap finishes with the new disk in: one `EJECT`, one `INSERT`.
- [ ] **A swap that can't open its image:** with the drive idle, pull the SD card out, then type `]`. The console prints `# can't open ...; putting ... back`, then `# can't open that either; the drive stays empty`. `s` shows `disk=0`, `gw read` fails cleanly (no data, no hang), and `d` prints `# no disk to insert`. Put the card back and reboot (the card is only read at power-on).
- [ ] If a swap ever prints only `# can't open X; putting Y back` (a damaged file, say), check that `i` names Y, `gw read` matches Y's local copy, and `gw write` works.

## 13. The FDD Synth: sound

- [ ] Wire the MAX98357A and a speaker ([wiring.md](wiring.md)).
- [ ] Copy `firmware/samples/Placeholder/` and `firmware/samples/Recorded/` from the repo to `/samples/` on the card. The first time, the drive plays the first in name order.
- [ ] Power up and type `s`: `pack=Placeholder`.
- [ ] Type `k`: `# pack Recorded`, and `s` agrees. Its sounds are cut from a real drive; it has no insert or eject.
- [ ] Run `gw seek` and `gw read`: spin-up, the spin loop, clicks or seeks, spin-down. `[` and `]` add eject and insert.
- [ ] After a long `gw read` and a `gw write`, `s` should show `audio_underruns=0`. If not, core 0 stalled longer than the 93 ms queue: note what it was doing (`write_us_max` is the likely one).

## 14. The front panel

- [ ] Plug the OLED into the BB48's Qwiic socket, and wire the encoder and the action button ([wiring.md](wiring.md)).
- [ ] Power up: the console shows `# oled: found at 0x3c` and the home screen appears. `s` shows `oled=1` and `frames` counting up by about 10 a second.
- [ ] Turn the encoder clockwise: the volume screen, rising, and the sound gets louder. If it falls instead, set `ENCODER_REVERSED` in `firmware/src/config.h`.
- [ ] Press the encoder: the disk list. Turn to another disk and press: the Swap screen, the eject and insert sounds, then home with the new disk (`i` agrees).
- [ ] Press the action button: head trace, sounds, stats, home. Hold it for a second: the disk ejects (`DSKCHG`); hold again to insert.
- [ ] On the Sounds screen, press the encoder: the pack list, `>` on the one loaded. Choose the other and press: it loads (with the host using the drive, the screen says `LOADING WHEN IDLE` until it stops). A running motor carries on in the new pack's sound.
- [ ] **Remembered:** choose a disk, a pack and a volume, wait 5 seconds with the drive idle, and power off. Power on: the same three come back. `/FDDSYNTH.CFG` on the card holds them, and can be edited by hand.
- [ ] Delete `/FDDSYNTH.CFG`, or put nonsense in it: the drive still starts, on the first disk and pack at 75%.
- [ ] During a long `gw read` with the panel on, `audio_underruns` stays 0, `draw_us_max` is well under 6750 (the most `test_pc_panel_margin` allows: above that, a frame just as the head steps could make a cylinder late for a PC's 15 ms settle time), and `oled_aborts=0`. Also note `read_us_max` and `encode_us_max`: the margin assumes 1 ms and 3.1 ms; if they're higher, rerun the test with them. Then repeat slice 2's seek test: the panel must not make a read miss its settle time.

## 15. Real computers

Once the rig tests pass: a PC, then an Amiga, in [hardware-tests.md](hardware-tests.md).

## Rev C: the integrated board

Rev C ([pcb-revc.md](pcb-revc.md)) has the RP2350B, PSRAM, microSD and amp on the board, so there's nothing to wire but the panel. Its build is `revc`: the drive build under its own name.

Viewed from above with the silkscreen the right way up, J1 (floppy) is on the right, the SD slot on the left, USB-C on the bottom edge, and the panel headers along the top. Every header's pin 1 is on its left, the square pad.

1. **First power, USB-C only** (no floppy power, no cable). A new board's flash is empty, so the Mac should show an **RP2350** drive at once; allow the accessory if macOS asks.
   - If nothing appears at all (no drive, no `RP2350 Boot` in `ioreg -p IOUSB`), but macOS's port shows a connection, the board has power but the RP2350 isn't running. Measure `+5V`, `+3V3` (U7) and `+1V1` (at L1) against a working board. If those are fine, try BOOTSEL (SW1) held while you press RESET (SW2).
2. **Flash:** `pio run -e revc -t upload`. The board comes back as **FDDSynthPro**; allow the accessory again before its serial port appears.
3. **Console checks:**
   - `h`: `READY FDDSynthDuo <version> slice5`.
   - `s`: `core1=5`, and `cached=160/160` (the disk is in PSRAM).
   - `i` and `l`: with a card in, the remembered image and the card's list (the card is read at power-on, so restart with `!` after inserting one).
   - `p`: every input `OFF`.
4. **Sound:** a speaker on J5 (JST-PH), then `d`, `d`: an eject and an insert.
5. **Panel** (power off to plug in):
   - OLED on J2: GND, 3.3 V, SCL, SDA. Check the module's own pin labels first: some put VCC first. `s` should show `oled=1` and `frames` counting.
   - Encoder on J3: A, B, SW, 3.3 V, GND (a KY-040's CLK, DT, SW, +, GND). If it turns the wrong way, swap A and B.
   - Button on J4: ACTION_BTN, GND.
6. **The host:** J7 (PC term) **off** for the FeatherWing, on for a real PC. Power the board before the Feather and unplug the Feather first. Then the rig tests, from step 5 above, with `PIO_ENV=revc`.

### Results: 4 December 2026

- **Board 1:** dead on USB. macOS saw its CC resistors, but nothing on D+/D−: the RP2350 isn't running. The design checks out (the second board works), so it's an assembly fault; not yet measured.
- **Board 2:** USB, flash, PSRAM, microSD, the amp and speaker and the OLED all work (`draw_us_max` 1.5 ms).
  - Rig tests against the Feather (0.25.0-dev.4): slices 1, 2 and 5 pass, which covers the SN7407 outputs and J1.
  - Slice 4's `test_every_step_is_heard` failed once on 80 steps against 79. The Feather asserts select and STEP for 15 µs at a command's start, which the trace counts as a step. Rev B failed the same way on 4 November.
  - Slice 3 failed only because `~/fdd-images/FREEDOS.IMG` was older than the card's.
  - The encoder works.
  - The same evening, on the Evesham: POST, reads, disk changes, a 300 KB write compared with `FC /B`, `FORMAT A: /U` with every track verified first time, and FDDBench with 0 errors and 0 retries ([hardware-tests.md](hardware-tests.md#results-the-evesham-with-rev-c-4-december-2026-0250-dev4)).
  - Not yet tested: the action button, floppy power alone, and an Amiga.

## If something fails

- **Evidence.** Each failing test leaves a folder in `firmware/host/runs/` with the drive's trace and the `gw` transcript.
- **No activity at all.**
  - Check `p` while running `gw seek 0`; a select line should go `ON`.
  - Check the drive letter: try the other one.
  - Run the solder-bridge test again with the cable unplugged.
- **`gw` can't find the host.** Set `FDDPRO_GW_DEVICE` in `firmware/host/rig.env` to its port (`ls /dev/cu.usbmodem*`).
- **RDATA pulses look rounded** on the logic analyser: the FeatherWing's pull-up is too weak for 375 ns pulses. See the plan's risks.
