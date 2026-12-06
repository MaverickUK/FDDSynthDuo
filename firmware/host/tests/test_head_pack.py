"""The USB floppy session's cutter (scripts/make_head_pack.py) and listening
comparison (scripts/head_ab.py), on a session played out in simulation: the
plan from record_usb_floppy.py, timed as a USB drive runs it (its motor
started by a read and stopped 3 s after the last; steps at its own rate,
each step a thump that rings, louder from rest), recorded with room noise.
The cutter must measure the step period and the revolution and cut every
sound; the comparison must write its files."""
from __future__ import annotations

import json
import subprocess
import sys
from pathlib import Path

import numpy as np
import pytest
from scipy.io import wavfile

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "scripts"))

import make_head_pack as cutter  # noqa: E402
import record_usb_floppy as recorder  # noqa: E402

pytestmark = pytest.mark.sim

MIC_RATE = 48000
STEP_S = 0.0044       # the drive's step period
REV_S = 0.200         # 300 RPM
LATENCY_S = 0.025     # a read issued to the first step
MOTOR_OFF_S = 3.0     # the drive's own motor timeout
READ_S = 0.25         # a read that doesn't move the head


def thump(rate: int, f: float, ms: float, level: float, seed: int) -> np.ndarray:
    """A decaying ring at f Hz, with a click of noise at its start."""
    n = int(rate * ms / 1000)
    t = np.arange(n) / rate
    rng = np.random.default_rng(seed)
    click = rng.normal(0, 1, n) * np.exp(-t / 0.0015)
    return level * (np.sin(2 * np.pi * f * t) * np.exp(-t / 0.008) + 0.3 * click)


class Simulated:
    """The plan played out into a recording and a session log."""

    def __init__(self, folder: Path):
        rate = MIC_RATE
        plan = recorder.plan()
        dur = recorder.plan_seconds(plan) + sum(0.6 for k, _ in plan if k not in ("wait", "room")) + 40
        x = np.random.default_rng(1).normal(0, 1e-3, int(dur * rate))  # the room
        step_rest = thump(rate, 120, 60, 0.05, 2)    # a step from rest: the carriage swings
        step_run = thump(rate, 1500, 4, 0.004, 3)    # a step while moving: a small tick
        motor_on = np.zeros(len(x), bool)

        def add(sig: np.ndarray, t: float):
            i = int(t * rate)
            x[i: i + len(sig)] += sig[: len(x) - i]

        t, cyl, reads, last_read = 0.5, None, [], -10.0
        for kind, v in plan:
            if kind in ("wait", "room"):
                if kind == "room":
                    reads.append({"kind": "room", "t0": t, "t1": t + v})
                t += v
                continue
            to = int(v)
            t0 = t
            spinning = t - last_read < MOTOR_OFF_S and last_read > 0
            start = t + LATENCY_S
            if not spinning:
                start += 0.3  # spin-up first
                motor_on[int((t + LATENCY_S) * rate): int(start * rate)] = True
            n = abs(to - cyl) if cyl is not None else 0
            for k in range(n):
                add(step_rest if k in (0, n - 1) else step_run, start + k * STEP_S)
            t1 = start + n * STEP_S + READ_S
            motor_on[int((t + LATENCY_S) * rate): int((t1 + MOTOR_OFF_S) * rate)] = True
            reads.append({"kind": kind, "from": cyl, "to": to, "t0": t0, "t1": t1})
            cyl, t, last_read = to, t1, t1
        # The motor: a hum, and a soft thump every revolution while it runs.
        tt = np.arange(len(x)) / rate
        hum = 0.003 * np.sin(2 * np.pi * 300 * tt) * motor_on
        rev = np.zeros(len(x))
        rev[np.arange(0, len(x), int(REV_S * rate))] = 1
        rev = np.convolve(rev, thump(rate, 90, 30, 0.01, 4), "full")[: len(x)] * motor_on
        x += hum + rev
        folder.mkdir(parents=True, exist_ok=True)
        wavfile.write(folder / "recording.wav", rate, np.round(np.clip(x, -1, 1) * 32767).astype(np.int16))
        (folder / "session.json").write_text(json.dumps({"rate": rate, "reads": reads}))


@pytest.fixture(scope="module")
def run(tmp_path_factory):
    folder = tmp_path_factory.mktemp("usb-floppy")
    Simulated(folder)
    return folder


@pytest.fixture(scope="module")
def made(run, tmp_path_factory):
    out = tmp_path_factory.mktemp("pack")
    sounds, notes = cutter.make_pack(run, out, REPO / "samples" / "Placeholder", REPO / "samples" / "Recorded")
    return out, sounds, notes


def test_the_plan_moves_every_way():
    plan = [(k, v) for k, v in recorder.plan() if k not in ("wait", "room")]
    kinds = {k for k, _ in plan}
    assert {"spinup", "spin", "step", "seek", "stroke", "sequential"} <= kinds
    strokes = [v for k, v in plan if k == "stroke"]
    assert strokes.count(79) == 5 and strokes.count(0) == 5


def test_step_period_and_revolution(made):
    _, _, notes = made
    assert notes["step_ms"] == pytest.approx(STEP_S * 1000, rel=0.05)
    assert notes["cuts"]["revolution_ms"] == pytest.approx(REV_S * 1000, rel=0.02)


def test_every_sound(made):
    out, sounds, _ = made
    for name in cutter.NAMES:  # insert and eject too: borrowed
        assert (out / f"{name}.wav").exists(), name
        assert len(sounds[name]) > 0
    cuts = json.loads((out / "pack_notes.json").read_text())["cuts"]
    assert cuts["bump"].startswith("borrowed from Placeholder")
    assert cuts["grind"].startswith("borrowed from Recorded")
    for name in ("insert", "eject"):
        assert cuts[name].startswith("borrowed from Placeholder")
        assert len(sounds[name]) <= cutter.DOOR_S * cutter.RATE + 1
        assert abs(sounds[name][-1]) < 1e-3  # faded out


def test_balance_and_pool(made):
    _, sounds, _ = made
    peak = {k: np.abs(v).max() for k, v in sounds.items()}
    steps = max(peak["step_in"], peak["step_out"])
    assert max(peak.values()) == pytest.approx(cutter.PEAK, rel=0.01)  # the loudest at -1 dBFS
    assert max(peak.values()) <= cutter.PEAK + 1e-9  # the bump too: scaled, not clipped
    assert np.sum(np.abs(sounds["bump"]) >= cutter.PEAK - 1e-6) < 3
    # The travel is quieter than a step from rest; the stop sounds.
    assert peak["seek_in"] < steps / 2 and peak["stop_in"] > peak["seek_in"]
    # The grind sits over the travel, as it does over a seek in Recorded, but under a step.
    assert peak["seek_in"] < peak["grind"] <= steps * 1.0001
    assert sum(len(v) for v in sounds.values()) * 2 <= cutter.POOL_BYTES


def test_limit_makes_it_louder(run, made, tmp_path):
    # --limit holds the thumps' peaks down and raises everything else by as much.
    _, plain, _ = made
    loud, notes = cutter.make_pack(run, tmp_path, REPO / "samples" / "Placeholder", None, 6)
    assert notes["limit_db"] == 6
    assert np.abs(loud["seek_in"]).max() == pytest.approx(np.abs(plain["seek_in"]).max() * 10 ** (6 / 20), rel=0.01)
    assert np.abs(loud["seek_in"]).max() <= cutter.PEAK
    peaks = [np.abs(v).max() for k, v in loud.items() if k != "bump"]
    assert max(peaks) == pytest.approx(cutter.PEAK, rel=0.01) and max(peaks) <= cutter.PEAK + 1e-9


def test_bass_is_held_for_the_speaker(run, made, tmp_path):
    # --highpass takes out the step's 120 Hz thump, and --bass keeps what the
    # speaker's cone sees under the ceiling; what it can play is louder for it.
    _, plain, _ = made
    held, notes = cutter.make_pack(run, tmp_path, REPO / "samples" / "Placeholder", None, 0, 300, -15)
    assert notes["highpass_hz"] == 300 and notes["bass_db"] == -15
    heads = [k for k in held if k not in ("bump", "grind", "insert", "eject")]  # cut here, not borrowed
    assert max(cutter.excursion(held[k]) for k in heads) == pytest.approx(10 ** (-15 / 20), rel=0.01)
    assert max(np.abs(v).max() for v in held.values()) <= cutter.PEAK + 1e-9
    assert cutter.excursion(held["step_in"]) < cutter.excursion(plain["step_in"]) / 4  # 12 dB less
    # A loop is filtered as a loop: no step at its seam.
    for k in cutter.LOOPS:
        v = held[k]
        assert abs(v[0] - v[-1]) <= np.abs(np.diff(v)).max() + 1e-9


def test_loops_are_whole(made):
    _, sounds, _ = made
    n_step = int(round(STEP_S * cutter.RATE))
    assert len(sounds["seek_in"]) == cutter.TRAVEL_STEPS * n_step  # a whole stroke, played from the head's place
    assert len(sounds["seek"]) == cutter.LOOP_STEPS * n_step
    assert len(sounds["spin"]) == pytest.approx(cutter.SPIN_REVS * REV_S * cutter.RATE, rel=0.02)


def test_the_comparison_writes_every_stretch(run, made, tmp_path):
    pack_dir, _, _ = made
    # head_ab looks packs up under samples/: put this one there for the run, then take it away.
    target = REPO / "samples" / "_test_head_pack"
    import shutil
    shutil.copytree(pack_dir, target, dirs_exist_ok=True)
    try:
        r = subprocess.run([sys.executable, str(REPO / "scripts" / "head_ab.py"), str(run),
                            "--packs", "_test_head_pack", "--out", str(tmp_path)], capture_output=True, text=True)
        assert r.returncode == 0, r.stderr
    finally:
        shutil.rmtree(target)
    for stretch in ("steps", "seeks", "strokes", "sequential"):
        assert (tmp_path / f"{stretch}_real.wav").exists()
        assert (tmp_path / f"{stretch}__test_head_pack.wav").exists()
    assert (tmp_path / "ab.wav").exists()
