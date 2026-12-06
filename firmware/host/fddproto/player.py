"""Plays a drive's sound events (ACT lines) with a sample pack, into a WAV:
what the FDD Synth will sound like, before it exists.

    .venv/bin/python -m fddproto.player <trace> <out.wav> [--pack <folder>]

<trace> is anything holding ACT lines: a drive's serial log, a rig run's
trace, or the virtual PC's session (.pio/native-tests/pc_session_act.txt,
written by test/run_native_tests.sh). The pack defaults to
samples/Placeholder.

The rules are the ones the synth's firmware will follow (docs/activity.md):
  MOTOR_ON    spinup.wav, then spin.wav looping until MOTOR_OFF
  MOTOR_OFF   the spin loop stops; spindown.wav
  STEP        step_in.wav or step_out.wav by the step's direction (else step.wav)
  SEEK_START  seek_in.wav or seek_out.wav looping (else seek.wav), until SEEK_END.
              A direction's own is a whole stroke of travel (TRAVEL_STEPS
              step-periods), played from the head's place along it: in, from
              len * (cylinder - 2) // TRAVEL_STEPS; out, len * (77 - cylinder)
              // TRAVEL_STEPS (clamped to the stroke). seek.wav from its start
  SEEK_END    (at the seek's last step) with stop_in.wav or stop_out.wav, the
              seek's direction: the loop stops and the stop plays. Without:
              the loop runs one step-sample longer, the last click's tail
  BUMP        bump.wav, cutting the last bump.wav short if it's still playing.
              With grind.wav, a bump within GRIND_GAP_MS of the last is a
              grind: the last bump is cut, grind.wav loops from its start,
              and stops two knock-intervals (each at least 1 ms) after the
              last knock
  INSERT      insert.wav;  EJECT  eject.wav

The mix is the plain sum of everything playing, saturated to 16 bits, in
integers: exactly what the firmware's mixer (src/synth.*) does, so the two
can be compared sample for sample (host/tests/test_synth.py).
"""
from __future__ import annotations

import argparse
import array
import sys
import wave
from dataclasses import dataclass
from pathlib import Path

from fddproto import trace
from fddproto.paths import REPO

PACK = REPO / "samples" / "Placeholder"
LEAD_IN_S = 0.2   # silence before the first event
TAIL_S = 0.5      # after the last
# synth::Pack::NAMES: the first six are required, the rest optional.
NAMES = ("spinup", "spin", "spindown", "step", "seek", "bump", "insert", "eject",
         "step_in", "step_out", "seek_in", "seek_out", "stop_in", "stop_out", "grind")
GRIND_GAP_MS = 20  # synth::Mixer::GRIND_GAP_MS
TRAVEL_STEPS = 77  # synth::Mixer::TRAVEL_STEPS


@dataclass
class Pack:
    rate: int
    sounds: dict[str, list[int]]  # name -> 16-bit samples

    def own(self, name: str, inwards: bool, shared: str | None) -> str | None:
        """The sound for a direction: `name`_in or _out if the pack has it, else `shared`."""
        d = f"{name}_{'in' if inwards else 'out'}"
        return d if self.sounds.get(d) else shared


def load_pack(folder: Path) -> Pack:
    sounds, rate = {}, None
    for name in NAMES:
        path = folder / f"{name}.wav"
        if not path.exists():
            continue  # insert/eject are optional
        with wave.open(str(path)) as w:
            if w.getnchannels() != 1 or w.getsampwidth() != 2:
                raise ValueError(f"{path}: must be mono 16-bit")
            if rate is None:
                rate = w.getframerate()
            elif w.getframerate() != rate:
                raise ValueError(f"{path}: every sample in a pack must have the same rate")
            sounds[name] = list(array.array("h", w.readframes(w.getnframes())))
    for required in ("spinup", "spin", "spindown", "step", "seek", "bump"):
        if required not in sounds:
            raise ValueError(f"{folder}: no {required}.wav")
    return Pack(rate, sounds)


def render(events: list[trace.Act], pack: Pack) -> list[int]:
    """Mixes the pack's sounds as the events call for them. Returns 16-bit samples."""
    if not events:
        return []
    t0 = events[0].t_us - int(LEAD_IN_S * 1e6)
    end_us = events[-1].t_us + int(TAIL_S * 1e6)
    rate = pack.rate
    out = [0] * ((end_us - t0) * rate // 1_000_000 + 1)

    def at(t_us: int) -> int:
        return (t_us - t0) * rate // 1_000_000

    def place(name: str, start: int):
        s = pack.sounds.get(name)
        if not s:
            return
        for i, v in enumerate(s, start):
            if i >= len(out):
                break
            out[i] += v

    def place_part(name: str, start: int, stop: int):
        s = pack.sounds.get(name)
        if not s:
            return
        for i in range(max(0, start), min(start + len(s), stop, len(out))):
            out[i] += s[i - start]

    def loop(name: str, start: int, stop: int, offset: int = 0):
        s = pack.sounds[name]
        for i in range(max(0, start), min(stop, len(out))):
            out[i] += s[(i - start + offset) % len(s)]

    def travel(inwards: bool, cylinder: int) -> tuple[str, int]:
        """The seek's sound, and where in it the seek starts."""
        name = pack.own("seek", inwards, "seek")
        if name == "seek":
            return name, 0
        k = cylinder - 2 if inwards else TRAVEL_STEPS - cylinder
        k = min(max(k, 0), TRAVEL_STEPS)
        return name, len(pack.sounds[name]) * k // TRAVEL_STEPS

    motor_on = seek_on = bump_at = None
    knock = grind_on = grind_stop = None  # the last knock; the grind loop's start and stop
    seek_in = False  # the running seek's direction
    for e in events:
        n = at(e.t_us)
        inwards = bool(e.args) and e.args[0] in ("IN", "INNER")
        if e.sound == "MOTOR_ON" and motor_on is None:
            place("spinup", n)
            motor_on = n + len(pack.sounds["spinup"])  # the loop takes over where spin-up ends
        elif e.sound == "MOTOR_OFF" and motor_on is not None:
            loop("spin", motor_on, n)
            place("spindown", n)
            motor_on = None
        elif e.sound == "STEP":
            place(pack.own("step", inwards, "step"), n)
        elif e.sound == "SEEK_START" and seek_on is None:
            seek_on, seek_in = n, inwards
            seek_name, seek_from = travel(inwards, int(e.args[1]))
        elif e.sound == "SEEK_END" and seek_on is not None:
            stop = pack.own("stop", seek_in, None)
            if stop:  # the head lands: the travel stops, the landing plays
                loop(seek_name, seek_on, n, seek_from)
                place(stop, n)
            else:  # until the last step's click dies away
                loop(seek_name, seek_on, n + len(pack.sounds[pack.own("step", seek_in, "step")]), seek_from)
            seek_on = None
        elif e.sound == "BUMP":
            if bump_at is not None:  # the last knock, damped by this one
                place_part("bump", bump_at, n)
                bump_at = None
            close = knock is not None and (n - knock) * 1000 <= GRIND_GAP_MS * rate
            since, knock = (n - knock if knock is not None else 0), n
            if close and pack.sounds.get("grind"):
                stop = n + 2 * max(since, rate // 1000)
                if grind_on is not None and grind_stop > n:
                    grind_stop = stop
                else:
                    if grind_on is not None:
                        loop("grind", grind_on, grind_stop)
                    grind_on, grind_stop = n, stop
            else:
                bump_at = n
        elif e.sound in ("INSERT", "EJECT"):
            place(e.sound.lower(), n)
    if bump_at is not None:
        place("bump", bump_at)
    if grind_on is not None:
        loop("grind", grind_on, grind_stop)
    if motor_on is not None:  # still spinning at the end of the trace
        loop("spin", motor_on, len(out))
    if seek_on is not None:
        loop(seek_name, seek_on, len(out), seek_from)

    return [32767 if v > 32767 else -32768 if v < -32768 else v for v in out]


def write_wav(path: Path, samples: list[int], rate: int):
    data = array.array("h", samples)
    with wave.open(str(path), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(data.tobytes())


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("trace", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--pack", type=Path, default=PACK)
    args = parser.parse_args(argv)
    events = trace.parse(args.trace.read_text().splitlines()).activity
    if not events:
        print(f"{args.trace}: no ACT lines", file=sys.stderr)
        return 1
    pack = load_pack(args.pack)
    samples = render(events, pack)
    write_wav(args.out, samples, pack.rate)
    print(f"{args.out}: {len(events)} events, {len(samples) / pack.rate:.1f} s")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
