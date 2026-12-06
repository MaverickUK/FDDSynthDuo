#!/usr/bin/env python3
"""Cuts a sample pack from a USB floppy session (scripts/record_usb_floppy.py),
with the head's sounds for each direction. The method and what each sound
is: docs/recording.md, "A USB floppy drive"; how the synth plays them:
docs/activity.md.

    scripts/make_head_pack.py host/runs/<time>-usb-floppy --name TeacUSB --borrow RealDrive --grind Recorded
    scripts/make_head_pack.py <run> --name TeacUSB --audition /tmp/teac.wav

What it measures in the run, and cuts:
  - The drive's step period: from each full stroke's first step to where
    its stopping step lands, over the 78 steps between.
  - step_in, step_out  one step from rest, each way: the most typical of the
                       single steps at cylinders 10, 30 and 50 (70, by the
                       inner end, rings brighter than the rest of the disk).
  - seek_in, seek_out  the head travelling a whole stroke: from the second
                       step of a full stroke to its last (77 step-periods:
                       cylinder 2 to 79 in, 77 to 0 out), the most typical
                       of the strokes. The synth plays it from where the
                       head is, so a seek sounds the part of the disk it
                       crosses. Its first RING_S, where the first step's
                       ring still sounds (the synth plays that step on its
                       own), is replaced by the stretch after it, crossfaded.
  - stop_in, stop_out  the head stopping: from the rise of each stroke's last
                       step, as it lands and rings.
  - step               a copy of step_in, for firmware that plays one
                       sound for both directions.
  - seek               20 steps from the middle of that stroke in, looped:
                       the same for firmware without the direction sounds.
  - spinup             the motor from rest to speed (from a spin-up read).
  - spin               whole revolutions of the disk turning, looped.
  - spindown           the motor stopping by itself after the last read.
  - bump               a USB floppy never knocks the stop (its controller
                       finds track 0 by the sensor): --borrow takes another
                       pack's, at that pack's level against its own step.
  grind                the head knocking the stop again and again: nor
                       does a USB floppy. --grind takes another pack's, at
                       that pack's level against its own seek (Recorded's
                       is 13 dB over its seek, as on the drive it came
                       from), and never louder than a step from rest.
One gain for the whole pack, its loudest sound (a step from rest) at
-1 dBFS, so the drive's balance holds; the borrowed bump no louder.

It writes samples/<name>/ (mono, 16-bit, 22.05 kHz, within the sample pool)
and pack_notes.json beside the WAVs: the measurements and where each cut
came from. Needs numpy and scipy (host/requirements.txt).
"""
from __future__ import annotations

import argparse
import json
import sys
from dataclasses import dataclass, field
from pathlib import Path

import numpy as np
from scipy import signal
from scipy.io import wavfile

REPO = Path(__file__).resolve().parent.parent
RATE = 22050
PEAK = 10 ** (-1 / 20)  # the pack's loudest sample at -1 dBFS (make_recorded_pack.py)
POOL_BYTES = 160 * 1024  # cfg::SAMPLE_POOL_MAX_BYTES
LOOP_STEPS = 10          # steps in the shared seek loop (a pack must have one; this firmware plays seek_in/seek_out)
TRAVEL_STEPS = 77        # step-periods in a travel sound (synth::Mixer::TRAVEL_STEPS)
RING_S = 0.070           # a step from rest rings this long
STEP_S = 0.070           # a step's cut, from its rise: its ring has died by then
STOP_S = 0.070
LIMIT_ATTACK_S = 0.001   # the limiter's look-ahead
LIMIT_RELEASE_S = 0.020  # and its recovery
HIGHPASS_ORDER = 4       # --highpass's slope: 24 dB an octave
# The speaker's cone moves with what's under its resonance (a 40 mm driver:
# about 350 Hz) and hardly with what's over: a 2nd-order low-pass there
# stands for how far it moves. --bass caps that.
SPEAKER_HZ = 350
LOOPS = ("spin", "seek", "seek_in", "seek_out")  # never limited: they must stay seamless
SPINUP_S = 0.60          # from the motor's start: at speed (the drive's read completes) by then
SPIN_REVS = 2            # a steady hum: a third turn cost 9 KB of the pool for little
SPINDOWN_S = 0.45        # its last 200 ms faded: the quiet tail after cost 15 KB, room for insert and eject
DOOR_S = 0.45            # a borrowed insert or eject, its last 30 ms faded: quiet by then

# Pack sounds the firmware knows, in its order (synth::Pack::NAMES).
NAMES = ("spinup", "spin", "spindown", "step", "seek", "bump", "insert", "eject",
         "step_in", "step_out", "seek_in", "seek_out", "stop_in", "stop_out", "grind")


# ---- The recording ------------------------------------------------------------------

@dataclass
class Move:
    kind: str
    frm: int
    to: int
    t0: float  # when the read was issued, in recording seconds

    @property
    def steps(self) -> int:
        return abs(self.to - self.frm)

    @property
    def direction(self) -> str:
        return "in" if self.to > self.frm else "out"


@dataclass
class Run:
    x: np.ndarray            # at RATE, high-passed
    moves: list[Move]
    reads: list[dict]        # session.json's, as they are
    notes: dict = field(default_factory=dict)

    def at(self, t: float) -> int:
        return int(round(t * RATE))


def load_run(folder: Path) -> Run:
    session = json.loads((folder / "session.json").read_text())
    rate, x = wavfile.read(folder / "recording.wav")
    x = x.astype(float) / 32768
    if rate != RATE:
        x = signal.resample_poly(x, RATE, rate)
    # The room's rumble (traffic, the building) is under 40 Hz; a drive's lowest sound is its ~100 Hz carriage.
    x = signal.sosfiltfilt(signal.butter(2, 40, "hp", fs=RATE, output="sos"), x)
    moves = [Move(r["kind"], r["from"], r["to"], r["t0"]) for r in session["reads"]
             if r.get("from") is not None and r["to"] != r["from"]]
    return Run(x, moves, session["reads"])


LOW = signal.butter(4, [60, 400], "bp", fs=RATE, output="sos")   # the carriage's thump
HIGH = signal.butter(4, 800, "hp", fs=RATE, output="sos")        # the clicks and rattle


def envelope_db(y: np.ndarray, sos=None, ms: float = 3) -> np.ndarray:
    if sos is not None:
        y = signal.sosfiltfilt(sos, y)
    w = max(1, int(RATE * ms / 1000))
    return 20 * np.log10(np.sqrt(np.convolve(y ** 2, np.ones(w) / w, "same")) + 1e-9)


def onset(run: Run, t0: float, window: float = 0.12) -> float:
    """The first step after a read was issued: where the 1 ms envelope first
    climbs 15 dB over the 250 ms before. A USB drive starts moving about
    25 ms after the read is issued."""
    a = run.at(t0)
    e = np.convolve(np.abs(run.x[a: a + run.at(window)]), np.ones(22) / 22, "same")
    room = np.median(np.abs(run.x[max(0, a - run.at(0.3)): a - run.at(0.05)]))
    hit = np.nonzero(e > room * 10 ** (15 / 20))[0]
    if not len(hit):
        raise ValueError(f"no step heard after {t0:.2f} s")
    return (a + hit[0]) / RATE


def thumps(run: Run, start: float, steps: int, period_guess: float = 0.0045) -> np.ndarray:
    """When each loud thump of a seek begins (s): where the low band's 5 ms
    envelope climbs through 10 dB under the seek's loudest. A step from rest
    rings for 20-25 ms; the 5 ms envelope keeps its ring one thump, and the
    head's travel between stays well under."""
    a = run.at(start - 0.005)
    e = envelope_db(run.x[a: a + run.at(period_guess * steps * 1.4 + 0.06)], LOW, 5)
    above = e > e.max() - 10
    ups = np.nonzero(above[1:] & ~above[:-1])[0] + 1
    return (a + ups) / RATE


def last_step(run: Run, start: float, steps: int, period_guess: float = 0.0045) -> float:
    """Where a seek's stopping step begins: its last loud thump."""
    return float(thumps(run, start, steps, period_guess)[-1])


def rise(run: Run, near: float, before: float = 0.012) -> int:
    """The sample where a step's sound starts, looking back from its peak:
    where the envelope first climbs 12 dB over the few ms before it."""
    i0, i1 = run.at(near - before), run.at(near) + 1
    e = np.convolve(np.abs(run.x[i0:i1]), np.ones(22) / 22, "same")
    base = np.median(e[: run.at(0.004)])
    return i0 + int(np.argmax(e > base * 4))


def typical(clips: list[np.ndarray]) -> int:
    """Which clip is closest to the median of all of them: the most typical."""
    m = np.median(np.stack(clips), 0)
    return int(np.argmin([np.sum((c - m) ** 2) for c in clips]))


def fade(y: np.ndarray, in_ms: float = 1.0, out_ms: float = 15.0) -> np.ndarray:
    y = y.copy()
    a, b = int(RATE * in_ms / 1000), int(RATE * out_ms / 1000)
    if a:
        y[:a] *= np.linspace(0, 1, a)
    if b:
        y[-b:] *= np.linspace(1, 0, b) ** 2
    return y


def loop(x: np.ndarray, start: int, length: int, crossfade: int) -> np.ndarray:
    """`length` samples from `start` that loop seamlessly: the samples just
    past the end fade into the start."""
    y = x[start: start + length + crossfade].copy()
    w = np.linspace(0, 1, crossfade)
    y[:crossfade] = y[:crossfade] * w + y[length: length + crossfade] * (1 - w)
    return y[:length]


# ---- Measuring ----------------------------------------------------------------------

def travel(x: np.ndarray, n_step: int) -> np.ndarray:
    """A stroke's travel with its first whole steps covering RING_S, where the
    first step's ring still sounds, replaced by the same number of steps
    after them, crossfaded into the rest."""
    y = x.astype(float).copy()
    ring = int(np.ceil(RING_S * RATE / n_step)) * n_step
    cf = int(0.004 * RATE)
    y[:ring] = x[ring: 2 * ring]
    w = np.linspace(0, 1, cf)
    y[ring - cf: ring] = x[2 * ring - cf: 2 * ring] * (1 - w) + x[ring - cf: ring] * w
    # The last step's thump begins just before its rise: fade it out, which
    # also keeps the loop's wrap (a seek longer than the stroke) from clicking.
    y[-cf:] *= w[::-1]
    return y


def step_period(run: Run) -> tuple[float, list[float]]:
    """Seconds a step, from the full strokes: over 78 steps, a stop found a
    few ms out is a small error (over a short seek, a revolution's thump
    taken for the stop is a large one)."""
    each = []
    for m in run.moves:
        if m.steps >= 70:
            th = thumps(run, onset(run, m.t0), m.steps)  # the first and last, found the same way
            each.append((th[-1] - th[0]) / (m.steps - 1))
    if not each:
        raise SystemExit("no full strokes in the run")
    return float(np.median(each)), each


def revolution(run: Run, a: int, b: int) -> float:
    """The disk's revolution (s) between samples a and b: the strongest
    repeat of the low band's envelope, 150-250 ms (240-400 RPM)."""
    e = envelope_db(run.x[a:b], LOW, 5)
    e = e - e.mean()
    ac = np.correlate(e, e, "full")[len(e) - 1:]
    lo, hi = run.at(0.15), run.at(0.25)
    return (lo + int(np.argmax(ac[lo:hi]))) / RATE


# ---- Cutting ------------------------------------------------------------------------

def cut_head(run: Run, period: float) -> tuple[dict[str, np.ndarray], dict]:
    sounds, notes = {}, {}
    n_step = int(round(period * RATE))
    for d in ("in", "out"):
        # A step from rest, mid-disk.
        clips, where = [], []
        for m in run.moves:
            if m.steps == 1 and m.kind == "step" and m.direction == d and min(m.frm, m.to) < 60:
                i = rise(run, onset(run, m.t0) + 0.004, 0.006)
                clips.append(run.x[i - run.at(0.001): i + run.at(STEP_S)])
                where.append((round(i / RATE, 3), m.frm, m.to))
        if not clips:
            raise SystemExit(f"no single steps {d} in the run")
        k = typical(clips)
        sounds[f"step_{d}"] = fade(clips[k], 0.5, 20)
        notes[f"step_{d}"] = f"{where[k][0]} s: cylinder {where[k][1]} to {where[k][2]}, the most typical of {len(clips)}"

        # The travel and the stop, from the full strokes: the travel ends
        # where the stop's cut begins.
        travels, loops, stops, lw, sw = [], [], [], [], []
        for m in run.moves:
            if m.steps >= 79 and m.direction == d:
                t = onset(run, m.t0)
                te = last_step(run, t, m.steps, period)
                i = rise(run, te + 0.004)
                end = i - run.at(0.001)
                travels.append(travel(run.x[end - TRAVEL_STEPS * n_step: end], n_step))
                mid = run.at((t + te) / 2) - LOOP_STEPS // 2 * n_step
                loops.append(loop(run.x, mid, LOOP_STEPS * n_step, run.at(0.004)))
                lw.append(round((end - TRAVEL_STEPS * n_step) / RATE, 3))
                stops.append(run.x[end: i + run.at(STOP_S)])
                sw.append(round(i / RATE, 3))
        if not travels:
            raise SystemExit(f"no full strokes {d} in the run")
        k = typical(travels)
        sounds[f"seek_{d}"] = travels[k]
        notes[f"seek_{d}"] = (f"{lw[k]} s on: a full stroke's travel, {TRAVEL_STEPS} steps from its second, "
                              f"the first {RING_S * 1000:.0f} ms (the start's ring) replaced; "
                              f"the most typical of {len(travels)}")
        if d == "in":  # the shared seek: a short loop, as the older packs' (the whole strokes are too big to copy)
            sounds["seek"] = loops[k]
            notes["seek"] = f"{LOOP_STEPS} steps from the middle of the same stroke in, looped"
        k = typical(stops)
        sounds[f"stop_{d}"] = fade(stops[k], 0.5, 20)
        notes[f"stop_{d}"] = f"{sw[k]} s: a full stroke's last step, from its rise; the most typical of {len(stops)}"
    sounds["step"] = sounds["step_in"]
    notes["step"] = "a copy of step_in"
    return sounds, notes


def cut_motor(run: Run) -> tuple[dict[str, np.ndarray], dict]:
    sounds, notes = {}, {}
    ups = [r for r in run.reads if r["kind"] == "spinup"]
    if not ups:
        raise SystemExit("no spin-ups in the run")
    # Spin-up: from the motor's start (the read's first sound) to speed.
    starts = [onset(run, r["t0"], 0.2) for r in ups]
    clips = [run.x[run.at(t) - run.at(0.002): run.at(t) + run.at(SPINUP_S)] for t in starts]
    k = typical(clips)
    sounds["spinup"] = fade(clips[k], 2, 10)
    notes["spinup"] = f"{starts[k]:.3f} s: a read with the motor stopped, {SPINUP_S} s from its start; the most typical of {len(clips)}"

    # Spin: whole revolutions, after the last read of a spin-up's run of reads
    # (no head moves, the motor still running), before it stops.
    spins = [r for r in run.reads if r["kind"] == "spin"]
    last = {}
    for r in spins:  # the last spin read before each spin-up's motor stop
        u = max(u for u in starts if u < r["t0"])
        last[u] = r
    loops, where, revs = [], [], []
    for u, r in last.items():
        a = run.at(r["t1"] + 0.3)
        b = a + run.at(1.5)
        rev = revolution(run, a, b)
        revs.append(rev)
        loops.append(loop(run.x, a, int(round(SPIN_REVS * rev * RATE)), run.at(0.02)))
        where.append(round(a / RATE, 3))
    n = min(len(c) for c in loops)
    k = typical([c[:n] for c in loops])
    sounds["spin"] = loops[k]
    rev = float(np.median(revs))
    notes["spin"] = f"{where[k]} s on: {SPIN_REVS} revolutions of {revs[k] * 1000:.1f} ms, looped; the most typical of {len(loops)}"

    # Spin-down: the drive stops its motor a few seconds after the last read,
    # with a thump. Find where the 150-600 Hz band (the motor) drops by 8 dB.
    band = signal.butter(4, [150, 600], "bp", fs=RATE, output="sos")
    clips, where = [], []
    for u, r in last.items():
        a = run.at(r["t1"] + 0.3)
        e = envelope_db(run.x[a: a + run.at(6.0)], band, 50)
        level = np.median(e[: run.at(1.0)])
        drop = np.nonzero(e[run.at(0.5):] < level - 8)[0]
        if not len(drop):
            continue
        stop = a + run.at(0.5) + drop[0]
        i = stop - run.at(0.15)
        clips.append(run.x[i: i + run.at(SPINDOWN_S)])
        where.append(round(i / RATE, 3))
    if not clips:
        raise SystemExit("no spin-down heard: is the session's last wait long enough for the motor to stop?")
    k = typical(clips)
    sounds["spindown"] = fade(clips[k], 0, 200)
    notes["spindown"] = f"{where[k]} s: the motor stopping by itself, {SPINDOWN_S} s; the most typical of {len(clips)}"
    return sounds, notes | {"revolution_ms": round(rev * 1000, 2)}


def read_wav(path: Path) -> np.ndarray:
    rate, y = wavfile.read(path)
    if rate != RATE:
        raise SystemExit(f"{path}: {rate} Hz, not {RATE}")
    return y.astype(float) / 32768


def limit(x: np.ndarray, ceiling: float) -> np.ndarray:
    """x with its peaks held to the ceiling: a gain that falls to meet each
    peak LIMIT_ATTACK_S ahead of it (so never a clipped sample) and recovers
    over LIMIT_RELEASE_S. Only a step's or stop's first few milliseconds go
    over: the thump's attack, not its ring."""
    need = np.minimum(1.0, ceiling / np.maximum(np.abs(x), 1e-12))
    ahead = int(LIMIT_ATTACK_S * RATE)
    # The lowest gain needed from here to `ahead` samples on, ramped down to it.
    g = np.array([need[i: i + ahead + 1].min() for i in range(len(x))])
    g = np.convolve(np.concatenate([np.ones(ahead), g]), np.ones(ahead + 1) / (ahead + 1), "valid")[: len(x)]
    g = np.minimum(g, need)  # the ramp's average can sit a hair over a peak's need
    # Release: the gain climbs back no faster than the time constant allows.
    a = np.exp(-1 / (LIMIT_RELEASE_S * RATE))
    out = g.copy()
    for i in range(1, len(out)):
        out[i] = min(g[i], a * out[i - 1] + (1 - a) * g[i])
    return x * out


def highpass(sounds: dict[str, np.ndarray], hz: float) -> dict[str, np.ndarray]:
    """Every sound without what's under `hz`: the carriage's thump, near
    110 Hz, which the Duo's 40 mm speaker can't play. At full scale it only
    throws the cone about, and the speaker rattles at every step from rest;
    cut, its peaks fall and the pack can be made louder. The original
    drive's packs (RealDrive, Recorded) hold 20-40 dB less there: the mic
    heard the USB drive's case thump. A loop is filtered as a loop (three
    turns, the middle kept), so its seam stays seamless."""
    sos = signal.butter(HIGHPASS_ORDER, hz, "hp", fs=RATE, output="sos")
    out = {}
    for k, v in sounds.items():
        if k in LOOPS:
            n = len(v)
            out[k] = signal.sosfilt(sos, np.tile(v, 3))[n: 2 * n]
        else:
            out[k] = signal.sosfilt(sos, v)
    return out


def excursion(x: np.ndarray) -> float:
    """How far x throws the speaker's cone, as a peak: x under SPEAKER_HZ."""
    return float(np.abs(signal.sosfilt(signal.butter(2, SPEAKER_HZ, "lp", fs=RATE, output="sos"), x)).max())


def balance(sounds: dict[str, np.ndarray], limit_db: float = 0.0,
            bass_db: float | None = None) -> tuple[dict[str, np.ndarray], float]:
    """One gain, the loudest sound at the peak: a step from rest, on a
    drive whose travel and motor are as quiet as a USB floppy's. (The older
    packs put a step 6 dB under, leaving room for a louder bump and for
    bumps piling up; the mixer no longer piles them, and at -7 dBFS this
    pack's motor was 6 dB under theirs.) The bump comes in after.

    With limit_db, every sound's peaks are first held limit_db under the
    loudest's (limit()), and the pack then gets that much more gain: the
    whole pack limit_db louder, the thumps' first milliseconds no louder.
    A step from rest peaks 20 dB over a DOS session's average, so the
    session could hardly be heard in a PC even at full volume.

    With bass_db, the gain is also held so no sound throws the speaker's
    cone further (excursion()) than a full-scale sine under SPEAKER_HZ at
    bass_db would. The original drive's packs stay under -15 dBFS there;
    TeacUSB, at -1, rattled the Duo's speaker at every step from rest."""
    top = max(np.abs(v).max() for v in sounds.values())
    if limit_db:
        ceiling = top * 10 ** (-limit_db / 20)
        for k, v in sounds.items():
            if np.abs(v).max() > ceiling:
                if k in LOOPS:
                    raise SystemExit(f"{k} is a loop and would be limited: lower --limit")
                sounds[k] = limit(v, ceiling)
        top = ceiling
    gain = PEAK / top
    if bass_db is not None:
        most = max(excursion(v) for v in sounds.values())
        gain = min(gain, 10 ** (bass_db / 20) / most)
    return {k: v * gain for k, v in sounds.items()}, gain


def borrow_bump(sounds: dict[str, np.ndarray], pack: Path) -> str:
    """The other pack's bump, at its level against that pack's step, put
    against this pack's step the same way: but never over the peak (scaled
    down to it, not clipped)."""
    bump, step = read_wav(pack / "bump.wav"), read_wav(pack / "step.wav")
    ours = max(np.abs(sounds[k]).max() for k in ("step_in", "step_out"))
    there = np.abs(bump).max() / np.abs(step).max()
    sounds["bump"] = bump * min(ours * there, PEAK) / np.abs(bump).max()
    here = np.abs(sounds["bump"]).max() / ours
    return (f"borrowed from {pack.name}: {20 * np.log10(there):+.1f} dB against a step there, "
            f"{20 * np.log10(here):+.1f} dB here (at the peak)")


def borrow_doors(sounds: dict[str, np.ndarray], pack: Path) -> str:
    """The other pack's insert and eject (a USB floppy's are a slot's, not a
    drive's: nothing to record), each at its level against that pack's step,
    as the bump, and cut to DOOR_S so they fit the pool."""
    step = np.abs(read_wav(pack / "step.wav")).max()
    ours = max(np.abs(sounds[k]).max() for k in ("step_in", "step_out"))
    for name in ("insert", "eject"):
        x = read_wav(pack / f"{name}.wav")[: int(DOOR_S * RATE)]
        there = np.abs(x).max() / step
        sounds[name] = fade(x * min(ours * there, PEAK) / np.abs(x).max(), 0, 30)
    return f"borrowed from {pack.name}, at its level against a step there, cut to {DOOR_S} s"


def rms(x: np.ndarray) -> float:
    return float(np.sqrt(np.mean(np.square(x, dtype=float))))


def borrow_grind(sounds: dict[str, np.ndarray], pack: Path) -> str:
    """The other pack's grind, at its loudness against that pack's seek, put
    against this pack's travel (seek_in) the same way: but no louder, at its
    peak, than a step from rest here."""
    grind, seek = read_wav(pack / "grind.wav"), read_wav(pack / "seek.wav")
    there = rms(grind) / rms(seek)
    level = rms(sounds["seek_in"]) * there / rms(grind)
    step = max(np.abs(sounds[k]).max() for k in ("step_in", "step_out"))
    level = min(level, step / np.abs(grind).max())
    sounds["grind"] = grind * level
    here = rms(sounds["grind"]) / rms(sounds["seek_in"])
    return (f"borrowed from {pack.name}: {20 * np.log10(there):+.1f} dB against its seek there, "
            f"{20 * np.log10(here):+.1f} dB against seek_in here")


def fit(sounds: dict[str, np.ndarray]) -> None:
    total = sum(len(v) for v in sounds.values()) * 2
    if total > POOL_BYTES:
        raise SystemExit(f"the pack is {total} bytes, over the {POOL_BYTES}-byte sample pool")


def write_wav(path: Path, y: np.ndarray) -> None:
    wavfile.write(path, RATE, np.round(np.clip(y, -1, 32767 / 32768) * 32768).astype(np.int16))


def make_pack(run_dir: Path, out: Path, borrow: Path | None,
              grind: Path | None = None, limit_db: float = 0.0,
              highpass_hz: float = 0.0, bass_db: float | None = None) -> tuple[dict[str, np.ndarray], dict]:
    run = load_run(run_dir)
    period, each = step_period(run)
    head, head_notes = cut_head(run, period)
    motor, motor_notes = cut_motor(run)
    sounds = head | motor
    if highpass_hz:
        sounds = highpass(sounds, highpass_hz)
    sounds, gain = balance(sounds, limit_db, bass_db)
    notes = {"run": run_dir.name, "step_ms": round(float(period) * 1000, 3),
             "step_ms_range": [round(float(min(each)) * 1000, 2), round(float(max(each)) * 1000, 2)],
             "gain_db": round(float(20 * np.log10(gain)), 1), "limit_db": limit_db,
             "highpass_hz": highpass_hz, "bass_db": bass_db, "cuts": head_notes | motor_notes}
    if borrow:
        notes["cuts"]["bump"] = borrow_bump(sounds, borrow)
        if (borrow / "insert.wav").exists() and (borrow / "eject.wav").exists():
            notes["cuts"]["insert"] = notes["cuts"]["eject"] = borrow_doors(sounds, borrow)
    if grind:
        notes["cuts"]["grind"] = borrow_grind(sounds, grind)
    fit(sounds)
    out.mkdir(parents=True, exist_ok=True)
    for name in NAMES:
        if name in sounds:
            write_wav(out / f"{name}.wav", sounds[name])
    (out / "pack_notes.json").write_text(json.dumps(notes, indent=1) + "\n")
    return sounds, notes


def audition(sounds: dict[str, np.ndarray]) -> np.ndarray:
    gap = np.zeros(int(0.4 * RATE))
    order = [("spinup", 1), ("spin", 4), ("step_in", 3), ("step_out", 3), ("seek_in", 4), ("stop_in", 1),
             ("seek_out", 4), ("stop_out", 1), ("bump", 1), ("grind", 3), ("spindown", 1)]
    parts = []
    for name, times in order:
        if name in sounds:
            parts += ([sounds[name]] + ([] if name.startswith(("spin", "seek", "grind")) and name != "spindown" else [gap])) * times
            parts.append(gap)
    return np.concatenate(parts)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("run", type=Path, help="a run folder from record_usb_floppy.py")
    ap.add_argument("--name", default="UsbFloppy", help="the pack's folder under samples/")
    ap.add_argument("--borrow", help="a pack under samples/ to take the bump, insert and eject from")
    ap.add_argument("--grind", help="a pack under samples/ to take the grind from")
    ap.add_argument("--limit", type=float, default=0.0, metavar="DB",
                    help="hold the thumps' peaks this far down and make the whole pack that much louder")
    ap.add_argument("--highpass", type=float, default=0.0, metavar="HZ",
                    help="take out what's under this (the speaker can't play it, and rattles); before --limit")
    ap.add_argument("--bass", type=float, metavar="DB",
                    help="hold the speaker's cone under this (dBFS under 350 Hz) so it doesn't rattle; -15 as the original drive's packs")
    ap.add_argument("--audition", type=Path, help="also write each sound in turn, to listen to")
    args = ap.parse_args()
    out = REPO / "samples" / args.name
    sounds, notes = make_pack(args.run, out, REPO / "samples" / args.borrow if args.borrow else None,
                              REPO / "samples" / args.grind if args.grind else None, args.limit,
                              args.highpass, args.bass)
    for name in NAMES:
        if name in sounds:
            v = sounds[name]
            print(f"  {name:9s} {1000 * len(v) / RATE:6.0f} ms  peak {20 * np.log10(np.abs(v).max() + 1e-9):6.1f} dBFS  "
                  f"{notes['cuts'].get(name, '')}")
    total = sum(len(v) for v in sounds.values()) * 2
    print(f"step {notes['step_ms']} ms (range {notes['step_ms_range']}), revolution {notes['cuts']['revolution_ms']} ms; "
          f"{total // 1024} KB of {POOL_BYTES // 1024} KB, in {out}")
    missing = [n for n in ("bump",) if n not in sounds]
    if missing:
        print(f"no {', '.join(missing)}: --borrow a pack for it, or the firmware won't load this one")
    if args.audition:
        write_wav(args.audition, audition(sounds))
    return 0


if __name__ == "__main__":
    sys.exit(main())
