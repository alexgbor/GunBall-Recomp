"""
Name:        check_translation.py
Description: compares the decompiled 68000 program (gb_headless) against the reference (gref: original program on
             MAME's 68000 core) frame by frame: state hashes (excluding the 68000 stack FFBC00-FFBFFF), IRQ 6 counts
             and cycles, sound latch writes, and byte-by-byte state diff on the first mismatch
Version:     0.2.0
Created:     27-11-2026

license:BSD-3-Clause
Usage: python tools/check_translation.py [--frames N] [--inputs FILE] [--dumps FROM:COUNT]
"""
import argparse
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BIN = ROOT / "build" / "bin"
OUT = ROOT / "build" / "check"
EXE = ".exe" if sys.platform == "win32" else ""
RANGES = [(0xFEC000, 0xFF4000), (0xFF8000, 0x1000000), (0x200000, 0x210000), (0x340000, 0x340800),
          (0x360000, 0x360800), (0x380000, 0x382000)]
STATE_SIZE = sum(end - start for start, end in RANGES)
WAIT_PCS = {"00022A", "000230"}


def address_of(offset):
    for start, end in RANGES:
        if offset < end - start:
            return start + offset
        offset -= end - start
    return None


def run_tool(exe, prefix, frames, inputs, dumps):
    command = [str(exe), "--regions", str(ROOT / "build" / "gunball.regions"), "--frames", str(frames),
               "--no-stack", "--hashes", str(OUT / f"{prefix}_hashes.txt"), "--irqs", str(OUT / f"{prefix}_irqs.txt"),
               "--latch", str(OUT / f"{prefix}_latch.txt")]
    if inputs:
        command += ["--inputs", str(inputs)]
    if dumps:
        command += ["--dumps", str(OUT / f"{prefix}_dumps.bin"), "--dumps-from", str(dumps[0]),
                    "--dumps-count", str(dumps[1])]
    subprocess.run(command, check=True)


def lines(path):
    return [line.split() for line in path.read_text().splitlines() if line.strip()]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--frames", type=int, default=600)
    parser.add_argument("--inputs")
    parser.add_argument("--dumps", help="FROM:COUNT, the frames whose states both write")
    args = parser.parse_args()
    if args.dumps:
        first, count = (int(n) for n in args.dumps.split(":"))
        args.dumps = (first, count)
    OUT.mkdir(parents=True, exist_ok=True)
    run_tool(BIN / f"gref{EXE}", "gref", args.frames, args.inputs, args.dumps)
    run_tool(BIN / f"gb_headless{EXE}", "headless", args.frames, args.inputs, args.dumps)

    gh, hh = lines(OUT / "gref_hashes.txt"), lines(OUT / "headless_hashes.txt")
    n = min(len(gh), len(hh))
    differ = [i for i in range(n) if gh[i][:2] != hh[i][:2]]
    idle_differ = [i for i in differ if gh[i][2] in WAIT_PCS]
    slow_total = sum(1 for i in range(n) if gh[i][2] not in WAIT_PCS)
    print(f"frames (no-stack hash): {len(gh)} in gref, {len(hh)} in gb_headless, {len(differ)} differ "
          f"({len(idle_differ)} idle, {len(differ) - len(idle_differ)}/{slow_total} slowdown snapshots)"
          + (f" (first at {differ[0]}: gref {' '.join(gh[differ[0]])}, gb_headless {' '.join(hh[differ[0]])})"
             if differ else ""))
    for i in differ[1:5]:
        print(f"    {i}: gref {' '.join(gh[i])}, gb_headless {' '.join(hh[i])}")

    gi, hi = lines(OUT / "gref_irqs.txt"), lines(OUT / "headless_irqs.txt")
    ni = min(len(gi), len(hi))
    irq_differ = [i for i in range(ni) if gi[i][:2] != hi[i][:2]]
    max_irq_delta = max((abs(int(gi[i][1]) - int(hi[i][1])) for i in range(ni)), default=0)
    print(f"IRQs: {len(gi)} in gref, {len(hi)} in gb_headless, {len(irq_differ)} differ in cycle "
          f"(max delta {max_irq_delta} cycles)")

    gl, hl = lines(OUT / "gref_latch.txt"), lines(OUT / "headless_latch.txt")
    nl = min(len(gl), len(hl))
    val_differ = [i for i in range(nl) if gl[i][1] != hl[i][1]]
    max_latch_delta = max((abs(int(gl[i][0]) - int(hl[i][0])) for i in range(nl)), default=0)
    print(f"sound latch: {len(gl)} in gref, {len(hl)} in gb_headless, {len(val_differ)} values differ "
          f"(max cycle delta {max_latch_delta} cycles)")

    dumped = [f for f in differ if args.dumps and args.dumps[0] <= f < args.dumps[0] + args.dumps[1]]
    if dumped:
        frame = dumped[0]
        with open(OUT / "gref_dumps.bin", "rb") as a, open(OUT / "headless_dumps.bin", "rb") as b:
            a.seek((frame - args.dumps[0]) * STATE_SIZE)
            b.seek((frame - args.dumps[0]) * STATE_SIZE)
            x, y = a.read(STATE_SIZE), b.read(STATE_SIZE)
        bd = [i for i in range(min(len(x), len(y))) if x[i] != y[i] and not (0xFFBC00 <= address_of(i) < 0xFFC000)]
        print(f"frame {frame}: {len(bd)} non-stack bytes differ")
        for i in bd[:24]:
            print(f"    {address_of(i):06X}: gref {x[i]:02X}, gb_headless {y[i]:02X}")
    sys.exit(1 if idle_differ or len(gi) != len(hi) or val_differ else 0)


if __name__ == "__main__":
    main()
