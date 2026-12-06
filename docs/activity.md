# Sound events

The original FDD Synth listens to the floppy cable and works out what the drive is doing from the select, motor, step and direction lines. FDD Synth Duo *is* the drive, so it knows rather than guesses:
- when the motor starts and stops;
- every step, and the cylinder it took the head to;
- when the head knocks against an end stop instead of moving;
- when a disk goes in or comes out.

This note covers the events, how steps become clicks or seeks, and a proposed sample pack. The code is `firmware/src/activity.*`, tested in `firmware/test/native/test_activity.cpp`.

## The events

The drive build prints one `ACT` line per event:

| Line | When | Suggested sound |
|---|---|---|
| `ACT <t> MOTOR_ON` | The motor line has been asserted for 1 ms | `spinup.wav`, then `spin.wav` looping |
| `ACT <t> MOTOR_OFF` | The motor line has been released for 1 ms | `spindown.wav` |
| `ACT <t> STEP IN\|OUT <cyl>` | One step, on its own (or a seek's first) | `step_in.wav` or `step_out.wav` (else `step.wav`): the head starting from rest |
| `ACT <t> SEEK_START IN\|OUT <cyl>` | A second step close behind the first: a seek begins | `seek_in.wav` or `seek_out.wav`, a whole stroke of travel played from where the head is (else `seek.wav` looping): the head travelling |
| `ACT <t> SEEK_END <cyl> <steps>` | No step for three of the seek's step periods (6-20 ms): the seek is over | `stop_in.wav` or `stop_out.wav`, the head landing, as the loop stops (without them, the loop rings on one `step.wav` longer) |
| `ACT <t> BUMP OUTER\|INNER` | A step out at cylinder 0, or in at the last cylinder: the head knocks the stop and stays put | `bump.wav`, cutting the last bump short if it's still ringing. Knocks within 20 ms of each other are the recalibrate "grind": with `grind.wav`, that loops instead |
| `ACT <t> INSERT` / `EJECT` | A disk goes in or out (console `d` now; a button later) | `insert.wav`, `eject.wav` |

The motor waits 1 ms (`DriveObserver::MOTOR_HOLD_US`) before it's heard either way: the Feather host pulses the motor line for up to 34 µs at the start of every command, as it sets its pins up, and a real motor doesn't notice that. 1 ms is nothing beside a spin-up.

`<t>` is the drive's microsecond clock. A seek's first step has already played as a `STEP`. `SEEK_END` is timed at the seek's last step, but printed (and heard, on the board) later, once the gap shows that the seek is over: three step periods, 9-18 ms for a PC's 3-6 ms steps.

## Clicks or a seek

A real drive clicks once per step. When steps come every few milliseconds, the clicks run together into a buzz. The tracker splits on the gap between steps (`activity::Config::seek_gap_us`, 20 ms):

| Host | Step interval | Sounds like |
|---|---|---|
| PC BIOS / DOS | 3–6 ms | A seek: one buzz |
| Greaseweazle | 10 ms | A seek |
| Feather + FeatherWing | 26 ms | A run of separate clicks |

The first step of a run always clicks at once: the second step tells the tracker it's a seek. A change of direction or a bump ends a seek.

A seek ends sooner than the 20 ms gap that starts one: once no step has come for three of its own step periods (`seek_end_periods`), but never under 6 ms (`seek_end_min_us`) or over 20 ms. A real carriage stops within a step of its last one, and the stop sound should come as close to that as the tracker can tell. A step after that is the head starting again: it clicks as any first step does, and a second close behind starts a new seek.

## Why the bump matters

A host looking for track 0 normally checks TRK00 before each step, so the head never hits the stop: the Greaseweazle, the Feather and a PC's controller all do. Some software doesn't. It steps out a fixed number of times and lets the head hammer the outer stop: that's the grinding sound of an old PC finding track 0, and of some copy-protection checks. A listen-only synth can't tell a bump from a step. This drive can, because the head model knows it's already at cylinder 0 (`head::Step::AtOuterStop`).

## What a real seek sounds like

Measured on a TEAC FD-05PUB USB floppy (6 December 2026, `scripts/record_usb_floppy.py`; [recording.md](recording.md#a-usb-floppy-drive)). Its controller steps every 4.15 ms:
- **A seek is three sounds, not one.**
  - The first step is a thump, as loud as a single step: the carriage starting from rest, a 100-150 Hz swing that rings for about 25 ms.
  - Then the head travels: a quiet whirr, about 25 dB under that thump at 60-400 Hz and 10 dB under it above 800 Hz.
  - Then the last step lands: a second thump, about 7 dB under the first, ringing for 40 ms.

  A full stroke (79 steps) is thump, 325 ms of whirr, thump.
- **The direction shows in the waveform.** A step in and a step out are near mirror images (correlation -0.9), and their spectra differ by only 1-4 dB mid-disk.
- **The tone follows where the head is.** By the inner cylinders (70-79) the drive rings about 8 dB brighter at 2.5-5 kHz. So a stroke out starts bright and lands dull (+13 dB at 2.5-5 kHz at its start, against a stroke in), and a stroke in does the opposite. A stroke in has 4.6 dB more 60-150 Hz rumble on the way.

One `seek.wav`, looped at one level from the second step to the end, has none of that: the start, the travel and the landing are one sound, and both directions are the same. Hence the head's sounds for each direction below. The loop still can't follow the head's position along a stroke (the inner end's brightness): that would need the travel sound to change with the cylinder.

## A sample pack

Following the HDD Synth packs (`spinup`, `idle`, `access`, `spindown`), an FDD pack is:

```
samples/<pack>/
├── spinup.wav     motor on
├── spin.wav       loops while the motor runs
├── spindown.wav   motor off
├── step.wav       one click
├── seek.wav       loops during a seek
├── bump.wav       the head hitting a stop
├── insert.wav     optional
├── eject.wav      optional
├── step_in.wav    optional, the head's sounds for each direction (in: towards
├── step_out.wav     the higher cylinders): a step from rest,
├── seek_in.wav      a whole stroke of travel (from a seek's second step),
├── seek_out.wav
├── stop_in.wav      and the landing at a seek's end
├── stop_out.wav
└── grind.wav      optional: the head held at the stop, knocking (looped)
```

How the synth plays the head's sounds (`synth::Mixer`, and `host/fddproto/player.py`, its spec):
- **`STEP`** plays `step_in` or `step_out` by the step's direction; a pack without one plays `step`. A seek's first step is a `STEP`, so this is also the start of every seek.
- **`SEEK_START`** plays `seek_in` or `seek_out` from the second step. Each is a whole stroke of travel, 77 step-periods: in, from the second step (cylinder 2) to cylinder 79; out, from 77 to 0. The synth starts it where the head is (`SEEK_START`'s cylinder: in, `length * (cyl - 2) / 77`; out, `length * (77 - cyl) / 77`, clamped to the stroke), so a seek across the inner cylinders sounds the inner cylinders' travel, and a long seek never hears the same short loop over and over. A seek longer than the stroke goes round again from its start. It plays at the recorded drive's step rate, whatever the host's. `seek` (the shared one) loops from its start, as before.
- **`SEEK_END`**, with `stop_in` or `stop_out` for the seek's direction, stops the loop at once and plays the stop: the head landing. Without a stop, the loop runs on for one step's length, the last click's tail, as before these sounds existed.

A **`BUMP`** cuts the last bump short if it's still playing, as a knock damps the ring of the one before. A grind is knocks 3 ms apart and a bump about 100 ms long: stacked, 30 of them summed to full scale and clipped, far louder than anything else (0.25.0-dev.7). Cut short, they were still a bump's loudest click 300 times a second: nothing a drive sounds like.

So a pack can have **`grind`**: the head held at the stop while the stepper keeps pulsing. A real one (`media/FDDSynth_ExampleBehaviours.m4a`, 4.8-5.4 s) is a steady buzz about 12 dB over a seek and 5 dB under a knock, its pulses about 2 ms apart, not a run of separate knocks. With `grind`, a bump within 20 ms of the last (`Mixer::GRIND_GAP_MS`) cuts the bump that started it and loops `grind` from its start; each further knock keeps it going, and it stops two knock-intervals (each at least 1 ms) after the last. The first knock of a run is a bump, as it is on a drive. A pack without `grind` damps its bumps as above.

Every direction sound is optional, alone or in any mix, so older packs play as they always did. The Sounds screen shows a `+` after `step` and `seek` when the pack has both directions of each, and after `bump` when it has `grind`. A pack that has them should still have `step.wav` and `seek.wav` (copies of the `_in` ones will do): the firmware needs them to load the pack, and firmware before 0.25.0-dev.5 plays only those.

Until a real drive is recorded, `firmware/samples/Placeholder/` holds a synthesised stand-in pack (mono, 16-bit, 22.05 kHz), made by `firmware/scripts/make_placeholder_samples.py`. It's a rough model of each mechanism, not a recording:
- `spin` is a motor hum with a once-per-revolution flutter;
- `step` is a damped tick over a small thump;
- `seek` loops ticks every 6 ms;
- `bump` is a heavier, lower tick.

`--demo demo.wav` writes a short session to listen to (`afplay demo.wav` on a Mac). `spin` and `seek` loop seamlessly: whole revolutions and whole steps, with their filters run circularly.

`firmware/samples/Recorded/` is cut from a recording of a real 3.5-inch drive (`media/FDDSynth_ExampleBehaviours.m4a`, the drive driven by the FDD Synth's software), by `firmware/scripts/make_recorded_pack.py`. The script's notes say where in the recording each sound comes from:
- `spinup` is the motor starting (a knock in the middle is cut out: it's the `bump`);
- `spin` is four revolutions of the idle disk (a soft thump every 199.8 ms), joined end to start;
- `step` is the most typical of a slow 79-step sweep across the disk;
- `seek` loops 20 steps 10 ms apart;
- `bump` is the loudest click in the recording, a step against the end stop;
- `grind` is 200 ms of the recalibrate's buzz (from 4.90 s), looped, at the pack's gain.

The recording has no insert or eject, so the pack has neither. It keeps the drive's own balance, with one gain for the whole pack: loud clicks over a quiet motor. `--audition out.wav` writes each sound in turn to listen to.

`firmware/samples/TeacUSB/` is cut from a TEAC FD-05PUB USB floppy (a slim drive, not the internal 3.5-inch drive the other recorded packs come from), by `firmware/scripts/make_head_pack.py` from a `scripts/record_usb_floppy.py` session ([recording.md](recording.md#a-usb-floppy-drive)). It's the first pack with the head's sounds for each direction. Its `pack_notes.json` gives the measurements and where each cut comes from; its bump is RealDrive's and its grind Recorded's, since a USB floppy never knocks its stop.

Put any number of packs on the card, one folder each under `/samples`. On the panel's Sounds screen, press the encoder for the list: turn to one and press to load it (console `k` loads the next). It loads once the drive is idle, and the drive remembers it across power-off (`/FDDSYNTH.CFG`). The first time, it plays the first folder in name order.

## Hearing it

`firmware/host/fddproto/player.py` plays any trace's `ACT` lines with a pack, into a WAV, by the synth's rules:
- spin-up, then the spin loop until `MOTOR_OFF`, then spin-down;
- a click per `STEP`;
- the seek loop from `SEEK_START` to `SEEK_END`;
- a bump, insert or eject sample where those happen.

```
cd host
.venv/bin/python -m fddproto.player ../.pio/native-tests/pc_session_act.txt session.wav
afplay session.wav
```

`pc_session_act.txt` is the virtual PC's DOS-like session (`firmware/test/run_native_tests.sh` writes it): boot, a file read across the disk, a file written, a disk swap. A drive's serial log works the same way, with `--pack` choosing another pack.

On the board itself, with no host on the cable, console `v` plays a line of moves through the drive's own tracker and mixer (`firmware/src/sound_test.h`): `m1 w800 c0 i79/3000 w500 o79/3000 m0` is the motor on, a full stroke in and back out at a PC's 3 ms, and the motor off. `firmware/scripts/sound_test.py --port COM5` plays a set of them (a PC's seeks, a USB floppy's and a PC's full strokes, a Greaseweazle, the Feather, a DOS session's moves, a blind recalibrate), and `--pack` loads a pack from the card first. Only the sound moves; the drive's head and image stay put.

Recording these from a real drive is easiest with a Greaseweazle or the Feather host driving it: `gw seek` to make single steps and seeks on demand, and a short sector loop to keep the motor running.

## Limits and open questions

- **Reads and writes sound the same as idle** on a 3.5-inch drive: the heads are always loaded. 5.25-inch drives with a head-load solenoid would add a `HEAD_LOAD` event.
- **Seek speed.** `SEEK_START` doesn't yet say how fast the steps come (the tracker knows, for when a seek ends: `Tracker::endGapUs`). A 3 ms seek and a 10 ms seek buzz at different pitches; the step interval could be reported for the synth to pick a sample or a playback rate.
  - **What a real PC seek is** (the Evesham's memo, 6 November 2026, 5.05 ms a step): a buzz that peaks 6.5 dB over a single step, as each step's ringing overlaps the next, with its energy at 800-3,200 Hz.
  - **The `rate-aware-seeks` branch** (0.24.0, not merged) plays one step's click at the measured rate, each cut short with a fade when the next comes. Cut short, the clicks never overlap, so a fast seek comes out quieter than one step, the opposite of the real thing. Its `SEEK_START` interval is worth keeping.
  - **Overlap-adding a whole recorded step** at 5.05 ms gets the loudness right (RMS within 1 dB of the real seek) but not the tone: about 12 dB too much at 400-800 Hz, the step rate's harmonics and a step-from-rest's body.
  - **So:** at rates near a pack's recorded seek, play its loop (resampled a little), with the rate it was cut at kept in the pack (RealDrive's: 5.05 ms); at slow rates, where steps really are separate (the Feather's 26 ms), overlap-add the step. Between them (a Greaseweazle's 10 ms) wants a recording to judge.
- **Tuning.** The 20 ms gap is a starting value. Listening against real hosts will refine it, and the synth may want two thresholds (a "fast click" region).
