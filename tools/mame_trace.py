"""
Name:        mame_trace.py
Description: MAME 0.289's own run of Gun Ball (tools/mame/trace.lua), compared frame by frame with gref's: the
             state's hash and the 68000's PC at every VBLANK, the IRQs taken and the sound latch's writes, cycle for
             cycle
Version:     0.1.0
Created:     27-11-2026

license:BSD-3-Clause
Usage: python tools/mame_trace.py [--frames N] [--inputs FILE] [--dumps FROM:COUNT] [--against PROGRAM] [--keep]
MAME is the MAME environment variable or D:/repositories/mame0289/mame.exe; the ROM set is rom/. gref is
build/bin/gref (--against another program that takes gref's options). Writes build/trace/: mame_*.txt and
gref_*.txt. With --dumps FROM:COUNT both write those frames' states (192 KB a frame), and the first of them that
differs is compared byte by byte (the addresses that differ).
"""
import argparse
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
MAME = Path(os.environ.get("MAME", "D:/repositories/mame0289/mame.exe"))
OUT = ROOT / "build" / "trace"
EXE = ".exe" if sys.platform == "win32" else ""
RANGES = [(0xFEC000, 0xFF4000), (0xFF8000, 0x1000000), (0x200000, 0x210000), (0x340000, 0x340800),
          (0x360000, 0x360800), (0x380000, 0x382000)]
STATE_SIZE = sum(end - start for start, end in RANGES)


def address_of(offset):
    for start, end in RANGES:
        if offset < end - start:
            return start + offset
        offset -= end - start
    return None


def run_mame(frames, inputs, dumps):
    env = dict(os.environ, GB_OUT=str(OUT / "mame_hashes.txt"), GB_FRAMES=str(frames),
               GB_IRQS=str(OUT / "mame_irqs.txt"), GB_LATCH=str(OUT / "mame_latch.txt"))
    if inputs:
        env["GB_INPUTS"] = str(Path(inputs).resolve())
    if dumps:
        env.update(GB_DUMPS=str(OUT / "mame_dumps.bin"), GB_DUMPS_FROM=str(dumps[0]), GB_DUMPS_COUNT=str(dumps[1]))
    command = [str(MAME), "gunball", "-rompath", str(ROOT / "rom"), "-video", "none", "-sound", "none",
               "-nothrottle", "-skip_gameinfo", "-nonvram_save", "-nvram_directory", str(OUT / "nvram"),
               "-cfg_directory", str(OUT / "cfg"), "-autoboot_script", str(ROOT / "tools" / "mame" / "trace.lua")]
    subprocess.run(command, env=env, check=True, cwd=MAME.parent, stdout=subprocess.DEVNULL)


def run_gref(program, frames, inputs, dumps):
    command = [str(program), "--regions", str(ROOT / "build" / "gunball.regions"), "--frames", str(frames),
               "--hashes", str(OUT / "gref_hashes.txt"), "--irqs", str(OUT / "gref_irqs.txt"),
               "--latch", str(OUT / "gref_latch.txt")]
    if inputs:
        command += ["--inputs", str(inputs)]
    if dumps:
        command += ["--dumps", str(OUT / "gref_dumps.bin"), "--dumps-from", str(dumps[0]),
                    "--dumps-count", str(dumps[1])]
    subprocess.run(command, check=True)


def lines(path):
    return [line.split() for line in path.read_text().splitlines() if line.strip()]


def compare_lists(name, mame, gref, show=5):
    differ = [i for i in range(min(len(mame), len(gref))) if mame[i] != gref[i]]
    print(f"{name}: {len(mame)} in MAME, {len(gref)} in gref, {len(differ)} differ"
          + (f" (first at {differ[0]}: MAME {' '.join(mame[differ[0]])}, gref {' '.join(gref[differ[0]])})"
             if differ else ""))
    for i in differ[1:show]:
        print(f"    {i}: MAME {' '.join(mame[i])}, gref {' '.join(gref[i])}")
    return differ


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--frames", type=int, default=600)
    parser.add_argument("--inputs")
    parser.add_argument("--dumps", help="FROM:COUNT, the frames whose states both write")
    parser.add_argument("--against", default=str(ROOT / "build" / "bin" / f"gref{EXE}"))
    parser.add_argument("--keep", action="store_true", help="reuse MAME's last run")
    args = parser.parse_args()
    if args.dumps:
        first, count = (int(n) for n in args.dumps.split(":"))
        args.dumps = (first, count)
    OUT.mkdir(parents=True, exist_ok=True)
    if not args.keep:
        run_mame(args.frames, args.inputs, args.dumps)
    run_gref(args.against, args.frames, args.inputs, args.dumps)
    hashes = compare_lists("frames (state hash, PC)", lines(OUT / "mame_hashes.txt"), lines(OUT / "gref_hashes.txt"))
    compare_lists("IRQs (cycle, PC)", lines(OUT / "mame_irqs.txt"), lines(OUT / "gref_irqs.txt"))
    compare_lists("sound latch (cycle, value)", lines(OUT / "mame_latch.txt"), lines(OUT / "gref_latch.txt"))
    dumped = [f for f in hashes if args.dumps and args.dumps[0] <= f < args.dumps[0] + args.dumps[1]]
    if dumped:
        frame = dumped[0]
        with open(OUT / "mame_dumps.bin", "rb") as a, open(OUT / "gref_dumps.bin", "rb") as b:
            a.seek((frame - args.dumps[0]) * STATE_SIZE)
            b.seek((frame - args.dumps[0]) * STATE_SIZE)
            x, y = a.read(STATE_SIZE), b.read(STATE_SIZE)
        differ = [i for i in range(min(len(x), len(y))) if x[i] != y[i]]
        print(f"frame {frame}: {len(differ)} bytes differ")
        for i in differ[:24]:
            print(f"    {address_of(i):06X}: MAME {x[i]:02X}, gref {y[i]:02X}")
    sys.exit(1 if hashes else 0)


if __name__ == "__main__":
    main()
