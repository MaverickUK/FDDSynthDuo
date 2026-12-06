#!/usr/bin/env python3
"""Listening comparison: stretches of a USB floppy session (the real drive)
against the synth playing the same moves with one or more packs, by the
firmware's rules (fddproto.player). For judging packs and rules by ear;
the method is in docs/recording.md, "A USB floppy drive".

    scripts/head_ab.py host/runs/<time>-usb-floppy --packs RealDrive TeacUSB --out /tmp/ab

For each stretch it writes <stretch>_real.wav and <stretch>_<pack>.wav, and
all of them in turn in ab.wav (each stretch: real, then each pack, a second
apart). Every version has the motor running throughout: the real drive's
own, and each pack's spin loop. The synth versions are levelled so their
spin loop matches the real motor's level (measured where the disk turns
with no head moves), and then one gain for each stretch's versions puts its
loudest peak at -1 dBFS: so within a stretch each version's head sounds
stand against the same motor, as they would at one volume setting.

The synth's events are what the drive's tracker makes of the moves: the
first step's STEP when it begins, then SEEK_START at the second step and
SEEK_END at the last (the run's measured step period apart), with each
read's first step where the recording first hears it.
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

import numpy as np

REPO = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO / "scripts"))
sys.path.insert(0, str(REPO / "host"))

import make_head_pack as cut  # noqa: E402
from fddproto import player, trace  # noqa: E402

RATE = cut.RATE
# Stretches of the session to compare: the reads whose kinds are listed.
STRETCHES = {
    "steps": ("step",),
    "seeks": ("seek",),
    "strokes": ("stroke",),
    "sequential": ("sequential",),
}


def stretch_reads(run: cut.Run, kinds: tuple[str, ...]) -> list[cut.Move]:
    return [m for m in run.moves if m.kind in kinds]


def act_lines(run: cut.Run, moves: list[cut.Move], period: float, t_base: float) -> list[str]:
    """ACT lines (microseconds from t_base) for the moves, as the tracker would make them."""
    lines = []
    for m in moves:
        t = cut.onset(run, m.t0)
        d = "IN" if m.direction == "in" else "OUT"
        us = lambda s: int(round((s - t_base) * 1e6))  # noqa: E731
        lines.append(f"ACT {us(t)} STEP {d} {m.frm + (1 if d == 'IN' else -1)}")
        if m.steps > 1:
            lines.append(f"ACT {us(t + period)} SEEK_START {d} 0")
            lines.append(f"ACT {us(t + period * (m.steps - 1))} SEEK_END {m.to} {m.steps}")
    return lines


def render(pack: player.Pack, lines: list[str], length: int, motor_lead: float) -> np.ndarray:
    """The pack playing the lines, the motor started motor_lead seconds before
    the stretch (so its spin-up is over), cut to the stretch."""
    lead_us = int(motor_lead * 1e6)
    events = trace.parse([f"ACT {-lead_us} MOTOR_ON"] + lines + [f"ACT {int(length / RATE * 1e6)} MOTOR_OFF"]).activity
    y = np.array(player.render(events, pack), float) / 32768
    a = int((player.LEAD_IN_S + motor_lead) * RATE)
    y = y[a: a + length]
    return np.pad(y, (0, length - len(y)))


def rms(y: np.ndarray) -> float:
    return float(np.sqrt(np.mean(y ** 2)) + 1e-12)


def motor_level(run: cut.Run) -> float:
    """The real motor's RMS, from the stretches of the disk turning with no
    head moves (after each spin-up's last read), the median."""
    levels = []
    for r in run.reads:
        if r["kind"] == "spin":
            a = run.at(r["t1"] + 0.3)
            levels.append(rms(run.x[a: a + run.at(0.6)]))
    if not levels:
        raise SystemExit("no spin reads in the run to level the motor by")
    return float(np.median(levels))


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("run", type=Path)
    ap.add_argument("--packs", nargs="+", default=["RealDrive", "TeacUSB"], help="packs under samples/")
    ap.add_argument("--out", type=Path, required=True, help="a folder for the WAVs")
    args = ap.parse_args()
    run = cut.load_run(args.run)
    period, _ = cut.step_period(run)
    packs = {name: player.load_pack(REPO / "samples" / name) for name in args.packs}
    for name, p in packs.items():
        if p.rate != RATE:
            raise SystemExit(f"{name}: {p.rate} Hz, not {RATE}")
    args.out.mkdir(parents=True, exist_ok=True)
    print(f"step period {period * 1000:.2f} ms; packs {', '.join(packs)}")

    motor = motor_level(run)
    sections, everything = [], []
    for stretch, kinds in STRETCHES.items():
        moves = stretch_reads(run, kinds)
        if not moves:
            continue
        t_base = moves[0].t0 - 0.5
        t_end = moves[-1].t0 + 1.2
        real = run.x[run.at(t_base): run.at(t_end)]
        lines = act_lines(run, moves, period, t_base)
        versions = {"real": real}
        for name, p in packs.items():
            y = render(p, lines, len(real), motor_lead=len(p.sounds["spinup"]) / RATE + 0.5)
            spin = rms(np.array(p.sounds["spin"], float) / 32768)
            versions[name] = y * (motor / spin)
        sections.append((stretch, versions))
        print(f"  {stretch:10s} {len(moves):3d} moves, {len(real) / RATE:5.1f} s")
    # One gain for each stretch's versions: its loudest peak at -1 dBFS.
    gap = np.zeros(RATE)
    for stretch, versions in sections:
        g = 10 ** (-1 / 20) / max(np.abs(v).max() for v in versions.values())
        for name, y in versions.items():
            cut.write_wav(args.out / f"{stretch}_{name}.wav", y * g)
            everything += [y * g, gap]
        everything.append(gap)
    cut.write_wav(args.out / "ab.wav", np.concatenate(everything))
    print(f"wrote {args.out}: each stretch as real, then {', '.join(packs)}; ab.wav has them all in that order")
    return 0


if __name__ == "__main__":
    sys.exit(main())
