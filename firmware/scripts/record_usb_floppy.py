#!/usr/bin/env python3
"""Records a USB floppy drive for a sample pack, on Windows: drives the drive
by reading sectors on chosen cylinders (raw and uncached, through \\\\.\\A:)
while recording a microphone, and logs when each read was issued. Then
scripts/make_head_pack.py cuts the pack. The method: docs/recording.md,
"A USB floppy drive".

    scripts/record_usb_floppy.py --list-mics
    scripts/record_usb_floppy.py --mic Samson --check     # one stroke each way: are the levels right?
    scripts/record_usb_floppy.py --mic Samson             # the session, into host/runs/<time>-usb-floppy/
    scripts/record_usb_floppy.py --dry-run                # the plan and its timing, no drive, no mic

A USB floppy can't be told to step: its own controller moves the head to the
cylinder a read asks for, at its own step rate, and it runs the motor itself
(on with a read, off a few seconds after the last). So every move here is a
read: of the cylinder the head is on (the motor alone), the next one (a
single step), or one further away (a seek). Reads move between heads and
sectors so the drive's own buffer never answers without the disk.

It records, in order:
  1. 3 s of the room, the motor stopped;
  2. three spin-ups from rest: reads on the head's own cylinder, 4 s of the
     disk turning, then the motor stopping by itself, and quiet;
  3. single steps in and out at cylinders 10, 30, 50 and 70, three of each;
  4. seeks of 2, 3, 5, 10, 20 and 40 cylinders, each way, three of each;
  5. five full strokes each way (0 to 79 and back);
  6. a sequential read: cylinders 20 to 30 and back, one step a read;
  7. 6 s more: the last spin-down, and the room.

The session takes about 3 minutes. Keep the room quiet throughout.

Needs Windows, a USB floppy drive as A: with a disk in it (only read), and
numpy, scipy and sounddevice (host/requirements.txt).
"""
from __future__ import annotations

import argparse
import ctypes
import json
import sys
import threading
import time
from datetime import datetime
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
RUNS = REPO / "host" / "runs"
RATE = 48000

SECTOR = 512
SPT, HEADS, CYLS = 18, 2, 80  # a 1.44 MB disk
GAP_S = 1.0          # after each move: its ringing dies away before the next
SPIN_S = 4.0         # the disk turning, between a spin-up and the drive stopping its motor
MOTOR_STOP_S = 8.0   # from the last read to well past the drive's own motor timeout (about 3 s)


class Floppy:
    """Raw, uncached sector reads on a USB floppy drive."""

    def __init__(self, path: str = r"\\.\A:"):
        import ctypes.wintypes as wt
        k32 = ctypes.WinDLL("kernel32", use_last_error=True)
        k32.CreateFileW.restype = wt.HANDLE
        k32.CreateFileW.argtypes = [wt.LPCWSTR, wt.DWORD, wt.DWORD, ctypes.c_void_p, wt.DWORD, wt.DWORD, wt.HANDLE]
        k32.SetFilePointerEx.argtypes = [wt.HANDLE, ctypes.c_longlong, ctypes.c_void_p, wt.DWORD]
        k32.ReadFile.argtypes = [wt.HANDLE, ctypes.c_void_p, wt.DWORD, ctypes.POINTER(wt.DWORD), ctypes.c_void_p]
        k32.VirtualAlloc.restype = ctypes.c_void_p
        k32.VirtualAlloc.argtypes = [ctypes.c_void_p, ctypes.c_size_t, wt.DWORD, wt.DWORD]
        GENERIC_READ, SHARE_RW, OPEN_EXISTING = 0x80000000, 3, 3
        NO_BUFFERING, WRITE_THROUGH = 0x20000000, 0x80000000  # past Windows' cache, to the drive
        h = k32.CreateFileW(path, GENERIC_READ, SHARE_RW, None, OPEN_EXISTING, NO_BUFFERING | WRITE_THROUGH, None)
        if h in (None, wt.HANDLE(-1).value):
            raise SystemExit(f"can't open {path} (error {ctypes.get_last_error()}): is the drive A: with a disk in?")
        self.k32, self.h, self.wt = k32, h, wt
        self.buf = k32.VirtualAlloc(None, 4096, 0x3000, 0x04)  # sector-aligned, as unbuffered reads need
        self.turn = 0

    def read(self, cyl: int) -> tuple[float, float]:
        """Reads a sector on `cyl` (a different head and sector each time).
        Returns when the read was issued and when it finished (perf_counter)."""
        self.turn += 1
        head, sector = self.turn % HEADS, (self.turn * 7) % SPT
        lba = (cyl * HEADS + head) * SPT + sector
        t0 = time.perf_counter()
        n = self.wt.DWORD()
        if not (self.k32.SetFilePointerEx(self.h, lba * SECTOR, None, 0)
                and self.k32.ReadFile(self.h, self.buf, SECTOR, ctypes.byref(n), None)):
            raise SystemExit(f"read of cylinder {cyl} failed (error {ctypes.get_last_error()})")
        return t0, time.perf_counter()


def plan(check: bool = False) -> list[tuple[str, int | float]]:
    """(kind, cylinder) for a read; ("wait", seconds) for a pause."""
    p: list[tuple[str, int | float]] = [("position", 40), ("wait", MOTOR_STOP_S), ("room", 3.0)]
    if check:
        return p + [("position", 0), ("wait", GAP_S), ("stroke", 79), ("wait", GAP_S), ("stroke", 0),
                    ("wait", MOTOR_STOP_S)]
    for _ in range(3):  # spin-ups from rest, the disk turning, the motor stopping
        p += [("spinup", 40), ("wait", 1.0)]
        t = 1.0
        while t < SPIN_S:  # reads on the same cylinder keep the motor running, no step
            p += [("spin", 40), ("wait", 1.0)]
            t += 1.0
        p += [("wait", MOTOR_STOP_S)]
    for c in (10, 30, 50, 70):  # single steps, each way
        p += [("position", c), ("wait", GAP_S)]
        for _ in range(3):
            p += [("step", c + 1), ("wait", GAP_S), ("step", c), ("wait", GAP_S)]
    for n in (2, 3, 5, 10, 20, 40):  # seeks, each way
        a = 20 if n < 40 else 0
        p += [("position", a), ("wait", GAP_S)]
        for _ in range(3):
            p += [("seek", a + n), ("wait", GAP_S), ("seek", a), ("wait", GAP_S)]
    p += [("position", 0), ("wait", GAP_S)]
    for _ in range(5):  # full strokes
        p += [("stroke", CYLS - 1), ("wait", GAP_S), ("stroke", 0), ("wait", GAP_S)]
    p += [("position", 20), ("wait", GAP_S)]
    for c in list(range(21, 31)) + list(range(29, 19, -1)):  # a sequential read, back to back
        p += [("sequential", c)]
    p += [("wait", MOTOR_STOP_S)]
    return p


def plan_seconds(p) -> float:
    return sum(v if k in ("wait", "room") else 0.3 for k, v in p)


def find_mic(name: str):
    import sounddevice as sd
    hostapis = sd.query_hostapis()
    for i, d in enumerate(sd.query_devices()):
        if d["max_input_channels"] and name.lower() in d["name"].lower() and "WASAPI" in hostapis[d["hostapi"]]["name"]:
            return i, d["name"]
    raise SystemExit(f"no WASAPI microphone matching {name!r}: try --list-mics")


def list_mics() -> str:
    import sounddevice as sd
    hostapis = sd.query_hostapis()
    return "\n".join(d["name"] for d in sd.query_devices()
                     if d["max_input_channels"] and "WASAPI" in hostapis[d["hostapi"]]["name"])


def levels(x, rate: int) -> tuple[float, float]:
    """The loudest 50 ms block's peak, and the 10th-percentile block's (the room), dBFS."""
    import numpy as np
    w = rate // 20
    n = len(x) // w
    pk = np.abs(x[: n * w].astype(float) / 32768).reshape(n, w).max(1)
    return 20 * np.log10(pk.max() + 1e-9), 20 * np.log10(np.percentile(pk, 10) + 1e-9)


def run(mic: str, out: Path, check: bool) -> None:
    import numpy as np
    import sounddevice as sd
    from scipy.io import wavfile

    device, device_name = find_mic(mic)
    floppy = Floppy()
    chunks, start = [], {}
    lock = threading.Lock()

    def on_audio(indata, frames, t, status):
        now = time.perf_counter()
        with lock:
            if "t" not in start:
                start["t"] = now - frames / RATE  # the first buffer's first frame, on the reads' clock
            chunks.append(indata[:, 0].copy())

    log, cyl = [], None
    p = plan(check)
    print(f"recording {device_name}, about {plan_seconds(p) / 60:.1f} min; keep the room quiet")
    with sd.InputStream(device=device, samplerate=RATE, channels=1, dtype="int16", callback=on_audio, latency="low"):
        while "t" not in start:
            time.sleep(0.01)
        time.sleep(0.5)
        for kind, v in p:
            if kind in ("wait", "room"):
                if kind == "room":
                    log.append({"kind": "room", "t0": time.perf_counter() - start["t"], "t1": None})
                time.sleep(float(v))
                if kind == "room":
                    log[-1]["t1"] = time.perf_counter() - start["t"]
                continue
            t0, t1 = floppy.read(int(v))
            log.append({"kind": kind, "from": cyl, "to": int(v), "t0": t0 - start["t"], "t1": t1 - start["t"]})
            print(f"  {kind:10s} {cyl!s:>4} -> {int(v):2d}  {1000 * (t1 - t0):6.1f} ms", flush=True)
            cyl = int(v)
    x = np.concatenate(chunks)
    peak, room = levels(x, RATE)
    out.mkdir(parents=True, exist_ok=True)
    wavfile.write(out / "recording.wav", RATE, x)
    (out / "session.json").write_text(json.dumps(
        {"rate": RATE, "mic": device_name, "drive": "A:", "recorded": datetime.now().isoformat(timespec="seconds"),
         "peak_dbfs": round(peak, 1), "room_dbfs": round(room, 1), "reads": log}, indent=1))
    print(f"{len(x) / RATE:.1f} s in {out}: loudest {peak:.1f} dBFS, room {room:.1f} dBFS")
    if peak > -3:
        print("too loud: it may have clipped. Turn the mic's input level down (Sound settings) and record again.")
    elif peak < -30:
        print("quiet: turn the mic's input level up, or move it closer.")
    elif check:
        print("levels look right: run the session without --check.")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--mic", default="Samson", help="part of the microphone's name (WASAPI): see --list-mics")
    ap.add_argument("--list-mics", action="store_true")
    ap.add_argument("--check", action="store_true", help="a short take: one stroke each way, to set the level")
    ap.add_argument("--dry-run", action="store_true", help="print the plan, touch nothing")
    ap.add_argument("--out", type=Path, help="default host/runs/<time>-usb-floppy")
    args = ap.parse_args()
    if args.list_mics:
        print(list_mics())
        return 0
    p = plan(args.check)
    if args.dry_run:
        for kind, v in p:
            print(f"  {kind:10s} {v}")
        print(f"{sum(k not in ('wait', 'room') for k, _ in p)} reads, about {plan_seconds(p) / 60:.1f} min")
        return 0
    if sys.platform != "win32":
        raise SystemExit("this script drives a USB floppy through Windows: see docs/recording.md for the Mac's way")
    out = args.out or RUNS / f"{datetime.now():%Y%m%d-%H%M%S}-usb-floppy{'-check' if args.check else ''}"
    run(args.mic, out, args.check)
    return 0


if __name__ == "__main__":
    sys.exit(main())
