#!/usr/bin/env python3
"""Plays head moves on FDD Synth Duo with no host on its cable, to listen to
the synth (console `v`, src/sound_test.h): the board's own tracker and mixer
play them, as they would a PC's steps. Only the sound moves.

    scripts/sound_test.py --port COM5 --list
    scripts/sound_test.py --port COM5                      # every scenario, in turn
    scripts/sound_test.py --port COM5 pc usb --pack TeacUSB
    scripts/sound_test.py --port COM5 --moves "m1 w800 c0 i79/3000 w500 o79/3000 w500 m0"

Each scenario is one or more lines of moves (sound_test.h's: m1/m0 the motor,
w<ms> a wait, c<cyl> where the head is, i<n>/<us> and o<n>/<us> steps in and
out that far apart). It prints the ACT lines the board makes, so you can see
which sounds played: STEP is a step from rest, SEEK_START to SEEK_END the
travel and, with a pack that has them, the landing.
"""
from __future__ import annotations

import argparse
import re
import sys
import time

import serial

# The hosts' step rates (docs/activity.md), microseconds.
PC, USB, GW, FEATHER = 3000, 4150, 10000, 26000


def seeks(period: int, distances=(1, 2, 5, 10, 20, 40, 79), gap_ms: int = 900) -> list[str]:
    """Seeks of each distance from cylinder 0, in and back out."""
    moves = " ".join(f"i{n}/{period} w{gap_ms} o{n}/{period} w{gap_ms}" for n in distances)
    return [f"m1 w900 c0 {moves} m0"]


def strokes(period: int, times: int = 3) -> list[str]:
    return [f"m1 w900 c0 " + " ".join(f"i79/{period} w1000 o79/{period} w1000" for _ in range(times)) + " m0"]


def dos_session() -> list[str]:
    """A DOS-like session at a PC's 3 ms: a recalibrate, the FAT and root
    directory (cylinders 0-1), a file read a cylinder at a time (a step
    every 200 ms, as a read takes a revolution), a seek to a file near the
    end and back for the FAT, and a write's verify."""
    seq = " ".join(f"i1/{PC} w200" for _ in range(8))
    return [
        f"m1 w700 c12 o12/{PC} w300 i1/{PC} w400 o1/{PC} w300 i19/{PC} w200 {seq} w300 o27/{PC} w400",
        f"c0 i66/{PC} w300 i1/{PC} w200 i1/{PC} w300 o68/{PC} w300 i33/{PC} w300 o33/{PC} w800 m0",
    ]


def grind() -> list[str]:
    """A recalibrate that doesn't check track 0: it steps out 80 times from
    wherever the head is, knocking the stop for the rest (some BIOSes and
    copy protection)."""
    return [f"m1 w900 c30 o80/{PC} w1000 m0"]


SCENARIOS = {
    "pc": ("A PC BIOS's seeks, 3 ms a step: 1, 2, 5, 10, 20, 40 and 79 cylinders, in and back out", seeks(PC)),
    "usb": ("Full strokes at a USB floppy's 4.15 ms, three each way (the TeacUSB pack's own rate)", strokes(USB)),
    "pc-strokes": ("Full strokes at a PC's 3 ms, three each way", strokes(PC)),
    "gw": ("A Greaseweazle's seeks, 10 ms a step", seeks(GW, (5, 20, 40))),
    "feather": ("The Feather's 26 ms steps: separate clicks", seeks(FEATHER, (1, 5, 10))),
    "dos": ("A DOS-like session's moves, at a PC's 3 ms", dos_session()),
    "grind": ("A blind recalibrate: 80 steps out from cylinder 30, knocking the stop", grind()),
}


class Duo:
    def __init__(self, port: str):
        self.s = serial.Serial(port, 115200, timeout=0.2)
        time.sleep(0.3)
        self.s.reset_input_buffer()

    def lines(self, seconds: float) -> list[str]:
        end, out, buf = time.time() + seconds, [], b""
        while time.time() < end:
            buf += self.s.read(4096)
            *done, buf = buf.split(b"\n")
            out += [d.decode(errors="replace").strip() for d in done]
        return out

    def ask(self, cmd: bytes, wait: float = 0.6) -> list[str]:
        self.s.write(cmd)
        return self.lines(wait)

    def pack(self) -> str:
        for line in self.ask(b"s"):
            m = re.search(r"\bpack=(\S+)", line)
            if m:
                return m.group(1)
        return ""

    def choose_pack(self, name: str) -> None:
        seen = []
        for _ in range(20):
            now = self.pack()
            if now.lower() == name.lower():
                return
            if now in seen:
                break
            seen.append(now)
            self.ask(b"k", 2.5)  # the next pack: loads once the drive is idle
        raise SystemExit(f"no pack {name!r} on the card: it has {', '.join(seen)}")

    def play(self, moves: str, timeout: float = 120) -> list[str]:
        self.s.write(b"v")
        time.sleep(0.05)
        self.s.write(moves.encode() + b"\n")
        acts, end = [], time.time() + timeout
        done = False
        while time.time() < end and not done:
            for line in self.lines(0.2):
                if line.startswith("ACT "):
                    acts.append(line)
                elif line.startswith("# sound test:"):
                    raise SystemExit(f"the board refused the moves: {line}")
                elif line == "# sound test done":
                    done = True
        if done:  # the last SEEK_END and MOTOR_OFF follow the done line
            return acts + [l for l in self.lines(0.5) if l.startswith("ACT ")]
        raise SystemExit("the sound test didn't finish: is the board running 0.25.0-dev.6 or later?")


def summary(acts: list[str]) -> str:
    kinds = [a.split()[2] for a in acts]
    return ", ".join(f"{k} x{kinds.count(k)}" for k in ("STEP", "SEEK_START", "SEEK_END", "BUMP") if k in kinds)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("scenarios", nargs="*", help="which to play (default all): " + ", ".join(SCENARIOS))
    ap.add_argument("--port", required=True)
    ap.add_argument("--pack", help="load this pack from the card first")
    ap.add_argument("--moves", help="play this line of moves instead")
    ap.add_argument("--pause", type=float, default=2.0, help="seconds between scenarios")
    ap.add_argument("--list", action="store_true")
    ap.add_argument("-v", "--verbose", action="store_true", help="print every ACT line")
    args = ap.parse_args()
    if args.list:
        for name, (what, _) in SCENARIOS.items():
            print(f"  {name:11s} {what}")
        return 0
    duo = Duo(args.port)
    ready = [l for l in duo.ask(b"h") if l.startswith("READY")]
    print(ready[0] if ready else "no READY line: is it the Duo?")
    if args.pack:
        duo.choose_pack(args.pack)
    print(f"pack {duo.pack()}")
    plan = [("moves", ("your moves", [args.moves]))] if args.moves else \
        [(n, SCENARIOS[n]) for n in (args.scenarios or SCENARIOS)]
    for i, (name, (what, lines)) in enumerate(plan):
        if i:
            time.sleep(args.pause)
        print(f"{name}: {what}", flush=True)
        acts = []
        for line in lines:
            acts += duo.play(line)
        if args.verbose:
            print("\n".join(f"    {a}" for a in acts))
        print(f"    {summary(acts)}", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
