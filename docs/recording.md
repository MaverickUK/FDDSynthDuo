# Recording a real drive for a sample pack

Two scripts turn a real 3.5-inch drive into a sample pack. `firmware/scripts/record_drive.py` drives the drive with `gw` while the Mac records it and logs when each action ran. `firmware/scripts/make_drive_pack.py` then cuts the pack from the recording and the log.

On Windows, a USB floppy drive and a USB mic do the same with no controller, and give the head's sounds for each direction: [A USB floppy drive](#a-usb-floppy-drive), below.

## Setup

- **The drive on the Feather's cable**, in place of the BB48R: unplug the carrier from the Feather. The FeatherWing doesn't power a drive, so give the drive its own 5 V (and 12 V, if it's an old one).
- **A disk in it.** `--writes` overwrites cylinders 38–42 with their own data, so it's safe on any disk, but use a spare one anyway.
- **The microphone** close to the drive (10–20 cm, beside it rather than on it), in a quiet room. The MacBook Air's own mic is too far away unless the Mac is right next to the drive.
- **Record on the phone with Voice Memos, not the Mac.** The iPhone as the Mac's microphone (Continuity) drops about 10 ms of audio every 85 ms (12% of it, measured with a tone: the pitch is right, the sound is chopped), and takes up to 40 s to start. Voice Memos: Settings → Apps → Voice Memos → Audio Quality → Lossless. Turn Continuity Camera off on the phone for the session (Settings → General → AirPlay & Continuity), and set the Mac's input to its own mic: otherwise any app that opens the microphone takes the phone over and stops the memo.
- **This drive's motor is quiet once it's turning** (13 dB over the room at 15 cm) and loud while it spins up. `--check` runs the motor for 15 s and says whether the mic hears it.

## Recording

The commands run from `firmware/`.

```
cd firmware
scripts/record_drive.py --no-record --writes      # with a Voice Memo running
scripts/record_drive.py --mic 1 --writes          # or the Mac's own mic (it waits for audio, and saves the offset)
```

It takes about 6 minutes, plus the prompts. It records, in order:
1. 4 s of the room;
2. single steps in and out at cylinders 10, 30, 50 and 70;
3. seeks of 2, 3, 5, 10, 20, 40 and 78 steps, each way;
4. steps past the outer stop, to get a bump, if the Feather's firmware will do it;
5. two long reads of one track, each followed by 4 s of quiet: spin-up, the disk turning, spin-down;
6. a read of five tracks (and with `--writes`, a write of them);
7. five ejects and five inserts.

At each `EJECT` or `INSERT` prompt, do it, wait for the drive to go quiet, then press Enter. Everything goes into `firmware/host/runs/<time>-drive/`: `recording.wav`, `session.jsonl` (when each action ran) and `gw.txt` (what `gw` said).

`--dry-run` tries the plan with no `gw` and no recording. `--no-record` leaves the recording to you (a phone, say): pass that file to the cutter with `--recording`.

## Cutting the pack

```
cd firmware
scripts/make_drive_pack.py host/runs/<time>-drive --recording memo.m4a --borrow Recorded --audition /tmp/drive.wav
```

`--recording` is the phone's file (AirDrop it over); the cutter finds the offset from the clicks. `--borrow Recorded` fills what the Feather can't record (the seek and the bump) from another pack, at that pack's levels. Inserts and ejects, done with a hand by the mic, are capped under the peak and don't set the pack's gain.

It writes `firmware/samples/Drive/` (`--name` for another name): step, seek, bump, spinup, spin, spindown, insert and eject. It also writes every seek whole into the run's `extras/` folder, with the measured step rate in `pack_notes.json`, for seek sounds that follow the rate (not in the firmware yet). It prints what it heard: steps found, the offset between the recording and the log, the step rate and the disk's revolution. Listen to the audition file before using the pack. Copy the folder to the card's `/samples/`, then pick it on the Sounds screen.

If it heard too few steps, the recording is too quiet or the offset is wrong: `--offset` sets it by hand (recording time minus log time). `firmware/host/tests/test_drive_pack.py` runs the cutter on a simulated session.

## What the Feather can't do

- **Turn the motor off:** after a command it can keep the motor running, so the session's spin-ups aren't from rest and its spin-downs are doubtful. `firmware/samples/RealDrive` (6 November) has real steps, spin, inserts and ejects, but its spin-up and spin-down want recording again: with a real Greaseweazle, or with the drive out of the case on a PC's cable (inside it, the PC's noise hides the motor: below).

- **Fast seeks:** it steps every 26 ms, so its seeks sound like separate clicks, which is what the drive itself does at that rate. A PC steps every 3–6 ms. Its seeks need a real Greaseweazle (`gw delays`), or a PC.
- **Bumps:** it stops stepping out at TRK00, and `gw seek` refuses a negative cylinder ("must be 0 or greater"). The cutter says if it heard no bump; `--borrow` takes another pack's.

**A PC does what it can't, but not everything:** its BIOS stops the motor 2 s after each access, and it seeks at 3-6 ms a step. A Voice Memo of a real drive in a PC running FDDBench gave the seek; the rest stayed out of reach (the Evesham, 6 November):

- **The seek: yes.** FDDBench's Full stroke (ten seeks of 79 steps) is a loud, clean buzz, 30 dB over the room, at the Evesham's 5.05 ms a step. A seek's peak is 6.5 dB over a single step's: overlapping steps ring together.
- **Spin-up, spin-down and the hum: no.** Inside the PC the motor doesn't show over the PC's own noise at all, even with the phone at the drive's front.
- **A bump: no.** The BIOS's recalibrate stops at TRK00 and never knocks.

## Cutting a seek from a PC recording

```
cd firmware
scripts/cut_seek.py memo.m4a --seeks 145.5:153.5 --steps 126.5:134.5 --step-ms 5.052 --pack samples/RealDrive --audition /tmp/seek.wav
```

It loops 40 whole steps from the middle of the median seek in `--seeks`, starting on a step, and writes the pack's `seek.wav` at the level that keeps it against the pack's `step.wav` as the recording had it against the single steps in `--steps`. If the pack no longer fits the sample pool, it shortens the spin-down, as the cutter does.

- **Finding the windows:** FDDBench's `FDDBENCH.LOG` timestamps each scenario. Line it up with the recording by a distinctive one: a sequential read clicks every 0.6 s, three revolutions a cylinder, and Full stroke is ten buzzes 0.8 s apart.
- **The step period:** from FDD Synth Duo's log of the same PC, a 79-step seek's `STEP` span over 78 (394,079 µs on the Evesham); or from the recording, where the buzz's peaks repeat.
- **The drive's speed** comes free: a sequential read's clicks are three revolutions apart by the phone's clock, which is independent of the PC (the Evesham's drive: 0.6016 s, 299.2 RPM).

`firmware/host/tests/test_cut_seek.py` runs it on a simulated recording.

`firmware/samples/RealDrive`'s seek comes from the Evesham's memo (`--seeks 145.5:153.5 --steps 126.5:134.5 --step-ms 5.052`); its steps, spin, inserts and ejects from the Feather session; its bump from Recorded. Its spin-up and spin-down are still the Feather's.

## A USB floppy drive

A USB floppy and a USB microphone on a Windows PC make a pack with no other hardware, and with the head's sounds for each direction (step, travel and landing, in and out: [activity.md](activity.md#a-sample-pack)). `firmware/scripts/record_usb_floppy.py` drives the drive and records the mic; `firmware/scripts/make_head_pack.py` cuts the pack; `firmware/scripts/head_ab.py` puts the synth beside the real drive to listen to. TeacUSB was made this way (6 December 2026: a TEAC FD-05PUB and a Samson Meteor Mic).

A USB floppy isn't the drive in a PC: it's a slim drive with its own controller, which picks the step rate (the TEAC's: 4.15 ms) and runs the motor itself. Its sounds are its own, so treat its pack as one drive's, and the method as the point: the same session on an internal drive needs a controller that steps on request (a Greaseweazle) in place of the reads.

### Setup

- **Windows, the drive as A:** with a disk in it. The session only reads it. Raw reads (`\.\A:`) need no admin rights.
- **The mic** 10-20 cm from the drive, beside it rather than on it, in a quiet room. `--list-mics` lists the inputs; `--mic` takes part of a name.
- **The level:** `--check` records one stroke each way and says whether the loudest peak sits between -30 and -3 dBFS. Set the mic's input level in Windows' Sound settings until it does: the Samson clipped at its +13 dB and sat at -15 dBFS at +10 dB.
- **Python:** numpy, scipy and sounddevice (`firmware/host/requirements.txt`).

### Recording

```
cd firmware
scripts/record_usb_floppy.py --mic Samson --check
scripts/record_usb_floppy.py --mic Samson
```

It takes about 3 minutes, unattended. A USB floppy can't be told to step: every move is a read of a sector on the cylinder wanted, and the drive's controller moves the head there at its own rate. So:
- a read on the head's own cylinder runs the motor with no step (each read a different head and sector, so the drive's buffer never answers without the disk);
- a read on the next cylinder is a single step;
- a read further away is a seek.

The plan, in order:
1. 3 s of the room, the motor stopped;
2. three spin-ups from rest, each followed by 4 s of reads on the same cylinder (the disk turning), then 8 s for the motor to stop by itself;
3. single steps in and out at cylinders 10, 30, 50 and 70, three each way;
4. seeks of 2, 3, 5, 10, 20 and 40 cylinders, three each way;
5. five full strokes each way (0 to 79 and back);
6. a sequential read, cylinders 20 to 30 and back, a step a read;
7. 8 s more: the last spin-down.

Moves are a second apart, so each one's ringing has died before the next. Everything goes into `firmware/host/runs/<time>-usb-floppy/`: `recording.wav` (48 kHz) and `session.json` (when each read was issued, on the recording's clock: the audio is captured in the same process).

### Cutting the pack

```
scripts/make_head_pack.py host/runs/<time>-usb-floppy --name TeacUSB --borrow RealDrive --grind Recorded --highpass 300 --bass -15 --audition /tmp/teac.wav
```

What it does, all at 22.05 kHz after a 40 Hz high-pass (the room's rumble):
- **Finds each move.** A read's first step comes about 25 ms after it's issued: the first point where the signal climbs 15 dB over the 250 ms before.
- **Measures the step period from the full strokes.** A step from rest is a 100-150 Hz thump that rings for 20-25 ms; the travel between is 25 dB quieter. In the 60-400 Hz band's 5 ms envelope, a stroke is two thumps: its first step and its last. The period is the time between them over 78 steps (the TEAC: 4.15 ms, every stroke within 0.03 ms). Shorter seeks aren't used: there a revolution's thump is easily taken for the stop.
- **Cuts each sound as the most typical of its takes**, the one closest to their median:
  - `step_in`, `step_out`: 70 ms from a single step's rise, at cylinders 10-50 (70 rings brighter, by the inner end);
  - `seek_in`, `seek_out`: a full stroke's whole travel, 77 step-periods from its second step to where its last step's stop is cut (the travel ends where the stop begins). The first 70 ms, where the first step's ring still sounds, is replaced by the same number of steps after it, with a 4 ms crossfade (the synth plays that step on its own), and the last 4 ms fade out (the last step's thump begins just before its rise). The synth plays it from the head's cylinder ([activity.md](activity.md#a-sample-pack)). A 20-step loop from the middle repeats 12 times a second, which is what a long seek sounded like before 0.25.0-dev.8;
  - `stop_in`, `stop_out`: 70 ms from the rise of a full stroke's last step;
  - `step`: a copy of `step_in`, for firmware that plays one sound both ways;
  - `seek`: 10 whole steps from the middle of the same stroke in, looped with a 4 ms crossfade, for the same (a copy of the whole stroke wouldn't fit in the sample pool);
  - `spinup`: 0.6 s from the motor's start (the drive's read completes at speed);
  - `spin`: 2 revolutions, measured by the envelope's repeat (the TEAC: 199.95 ms, 300 RPM), from where the disk turns with no head moves, looped;
  - `spindown`: 0.45 s from just before the motor's level drops by 8 dB, where the drive stops it by itself, its last 200 ms faded.
- **Fitting the pool:** the firmware holds a pack in 160 KB of RAM (`cfg::SAMPLE_POOL_MAX_BYTES`), and there's no more to give it. To make room for a borrowed insert and eject (44 KB), `spin` went from 3 revolutions to 2 (a steady hum: 9 KB), `spindown` from 0.8 s to 0.45 s (its quiet tail: 15 KB), and `seek` from 20 steps to 10 (2 KB: a pack must have one, but this firmware plays `seek_in`/`seek_out`). TeacUSB is 159 KB.
- **No bump, grind, insert or eject of its own:** a USB floppy finds track 0 by its sensor and never knocks the stop, and its slot has no mechanism to record. `--borrow` takes another pack's bump, at that pack's level against its own step, and its insert and eject the same way, cut to 0.45 s with a 30 ms fade (RealDrive's are quiet by then). TeacUSB borrows RealDrive's: under the bass ceiling below, at -16.8 and -21.4 dBFS. `--grind` takes another pack's grind (Recorded's, cut from a real recalibrate), at its loudness against that pack's seek, put against this pack's `seek_in`: Recorded's is 13 dB over its seek (in RMS), as on the drive it came from. It is never louder, at its peak, than a step from rest here: in TeacUSB, with the step's bass taken out, it reaches that cap, 9.4 dB over its travel rather than 13.3.
- **One gain for the whole pack,** its loudest sound (a step from rest) at -1 dBFS, so the drive's own balance holds: the TEAC's motor is quiet, about 25 dB under its steps. The older packs put a step 6 dB lower, to leave room for a louder bump; at that level TeacUSB's motor was 6 dB under RealDrive's and the pack sounded quiet beside it. The borrowed bump is scaled down to the peak, never clipped.
- **`--limit` makes the pack louder** (TeacUSB: 9 dB). In a real PC's case, with FDD Bench running, TeacUSB was hard to hear even at full volume. A step from rest is the loudest sound by far: its first 18 ms come within a few dB of full scale, while a DOS session averages about 20 dB under. So the volume can't go up without clipping the thumps. `--limit DB` first holds every sound's peaks `DB` under the loudest's, with a gain that ramps down over 1 ms ahead of each peak (no clipped sample) and recovers over 20 ms, then raises the whole pack by `DB`. Only the steps', stops' and bump's thumps are held down; the travel, motor and grind come up the full `DB`. Since a thump is loud for its whole first 18 ms, a session gets louder by less than `DB`: 6 dB of limiting gives about 3 dB on a session, 9 gives 4-5, and 12 gives 5-6 but flattens the thumps. Loops are never limited (they'd lose their seams): the cutter refuses a `--limit` that would. The rest has to come from the amp's gain (rev C fits R61 for 15 dB: [pcb-revc.md](pcb-revc.md#the-amp)). TeacUSB no longer uses it: `--highpass` and `--bass` did better (below).
- **`--highpass` and `--bass` keep the speaker from rattling, and make the pack louder** (TeacUSB: 300 Hz and -15 dBFS). With the `--limit 9` cut on the Duo's 40 mm speaker, every step from rest rattled it. The step's thump is a 100-150 Hz swing of the carriage, at full scale, and the mic heard the USB drive's case thump with it. A driver that small can't play 110 Hz: it only throws the cone to its ends. A cone moves with what's under its resonance (about 350 Hz) and hardly with what's over, so the cutter stands for its travel with a 2nd-order low-pass at 350 Hz (`excursion()`). The original drive's packs stay under -15 dBFS there (RealDrive's and Recorded's steps at -23, their loudest sounds at -15), and the `--limit 9` cut of TeacUSB reached -1. `--highpass HZ` takes out what's under `HZ` (4th order, a loop filtered as a loop so its seam stays seamless). `--bass DB` then holds the pack's gain so no sound's `excursion()` passes `DB`, as well as no peak passing -1 dBFS. A high-pass alone doesn't do it: with the pack turned back up to full scale, the thump's remains under 350 Hz come back nearly as strong. Nor does a bass ceiling alone: the 110 Hz thump would then hold the whole pack down. Together, at 300 Hz and -15 dBFS, the cone's travel is 14 dB less than the `--limit 9` cut's, and everything the speaker can play (over 350 Hz) is about 12 dB louder than in the 0.25.0-dev.8 pack: steps, landings, travel and motor, in the same balance. No limiting is needed. The grind and bump keep their levels. Over 300 Hz is still a thump on this speaker: the step's click and the carriage's ring. Choosing them: 200 or 250 Hz leaves more of the thump under 350 Hz, so the ceiling holds the pack 4-9 dB quieter.

It writes `firmware/samples/<name>/` and `pack_notes.json` beside the WAVs (the step period and its spread, the revolution, the gain, and where each cut came from), and prints the same. `firmware/host/tests/test_head_pack.py` runs it on a simulated session.

### Listening

```
scripts/head_ab.py host/runs/<time>-usb-floppy --packs RealDrive TeacUSB --out /tmp/ab
```

For each stretch of the session (the single steps, the seeks, the strokes, the sequential read) it writes the real drive and each pack playing the same moves by the firmware's rules (`fddproto.player`), separately and one after another in `ab.wav`. The synth's events are what the drive's tracker makes of each move: `STEP` at the first step, `SEEK_START` at the second, `SEEK_END` at the last, the measured period apart. Every version has its motor running throughout, levelled so each pack's spin loop matches the real motor; within a stretch, one gain puts the loudest at -1 dBFS. So the head's sounds are heard against the same motor, as at one volume setting.

Judge by ear: the numbers only say whether the envelopes line up, not whether it sounds like a drive.
