"""
Name:        mame_trace.py
Description: MAME 0.289's own run of Gun Ball (tools/mame/trace.lua), compared frame by frame with gref's (or
             gb_headless): the state's hash and the 68000's PC at every VBLANK, the IRQs taken, the sound latch's
             writes, and optionally every Nth frame's picture pixel for pixel
Version:     0.2.0
Created:     27-11-2026

license:BSD-3-Clause
Usage: python tools/mame_trace.py [--frames N] [--inputs FILE] [--dumps FROM:COUNT] [--pictures N]
                                  [--against PROGRAM] [--keep]
MAME is the MAME environment variable or D:/repositories/mame0289/mame.exe; the ROM set is rom/. gref is
build/bin/gref (--against another program that takes gref's options). Writes build/trace/: mame_*.txt and
gref_*.txt. With --dumps FROM:COUNT both write those frames' states (192 KB a frame), and the first of them that
differs is compared byte by byte. With --pictures N both write every Nth frame's 320x240 picture (300 KB a frame)
and every pixel's RGB is compared against MAME's screen:pixels().
"""
import argparse
import os
import shutil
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
WIDTH, HEIGHT = 320, 240
FRAME_BYTES = WIDTH * HEIGHT * 4


def address_of(offset):
    for start, end in RANGES:
        if offset < end - start:
            return start + offset
        offset -= end - start
    return None


def run_mame(frames, inputs, dumps, pictures_every, sound):
    env = dict(os.environ, GB_OUT=str(OUT / "mame_hashes.txt"), GB_FRAMES=str(frames),
               GB_IRQS=str(OUT / "mame_irqs.txt"), GB_LATCH=str(OUT / "mame_latch.txt"))
    if inputs:
        env["GB_INPUTS"] = str(Path(inputs).resolve())
    if dumps:
        env.update(GB_DUMPS=str(OUT / "mame_dumps.bin"), GB_DUMPS_FROM=str(dumps[0]), GB_DUMPS_COUNT=str(dumps[1]))
    if pictures_every > 0:
        env.update(GB_PICTURES=str(OUT / "mame_pictures.bin"), GB_PICTURES_EVERY=str(pictures_every))
    if sound:
        env.update(GB_SOUND=str(OUT / "mame_sound.txt"), GB_YM=str(OUT / "mame_ym.txt"),
                   GB_OKI=str(OUT / "mame_oki.txt"))
    # Clear MAME cfg so DIP switch overrides from a prior run do not persist
    shutil.rmtree(OUT / "cfg", ignore_errors=True)
    command = [str(MAME), "gunball", "-rompath", str(ROOT / "rom"), "-video", "none", "-sound", "none",
               "-nothrottle", "-skip_gameinfo", "-nonvram_save", "-nvram_directory", str(OUT / "nvram"),
               "-cfg_directory", str(OUT / "cfg"), "-autoboot_script", str(ROOT / "tools" / "mame" / "trace.lua")]
    subprocess.run(command, env=env, check=True, cwd=MAME.parent, stdout=subprocess.DEVNULL)


def run_gref(program, frames, inputs, dumps, pictures_every, sound):
    command = [str(program), "--regions", str(ROOT / "build" / "gunball.regions"), "--frames", str(frames),
               "--hashes", str(OUT / "gref_hashes.txt"), "--irqs", str(OUT / "gref_irqs.txt"),
               "--latch", str(OUT / "gref_latch.txt")]
    if inputs:
        command += ["--inputs", str(inputs)]
    if dumps:
        command += ["--dumps", str(OUT / "gref_dumps.bin"), "--dumps-from", str(dumps[0]),
                    "--dumps-count", str(dumps[1])]
    if pictures_every > 0:
        command += ["--pictures", str(OUT / "gref_pictures.bin"), "--pictures-every", str(pictures_every)]
    if sound:
        command += ["--sound-hashes", str(OUT / "gref_sound.txt"), "--ym-writes", str(OUT / "gref_ym.txt"),
                    "--oki-writes", str(OUT / "gref_oki.txt")]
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


def compare_pictures(mame_path, gref_path, every):
    """Compare MAME's 32-bit BGRA (alpha ignored: alpha_blend_r32 clears alpha) against gref's 32-bit BGRA."""
    mame = Path(mame_path).read_bytes()
    gref = Path(gref_path).read_bytes()
    n_mame = len(mame) // FRAME_BYTES
    n_gref = len(gref) // FRAME_BYTES
    count = min(n_mame, n_gref)
    same = 0
    differ_frames = []
    first_detail = None

    for idx in range(count):
        a = mame[idx * FRAME_BYTES:(idx + 1) * FRAME_BYTES]
        b = gref[idx * FRAME_BYTES:(idx + 1) * FRAME_BYTES]
        # Strip alpha channel (byte 3 of each BGRA pixel) since MAME's alpha_blend_r32 outputs alpha=0x00
        a_rgb = bytearray(WIDTH * HEIGHT * 3)
        b_rgb = bytearray(WIDTH * HEIGHT * 3)
        a_rgb[0::3], a_rgb[1::3], a_rgb[2::3] = a[2::4], a[1::4], a[0::4]
        b_rgb[0::3], b_rgb[1::3], b_rgb[2::3] = b[2::4], b[1::4], b[0::4]
        if a_rgb == b_rgb:
            same += 1
        else:
            frame = idx * every
            differ_frames.append(frame)
            if first_detail is None:
                diff_px = [p for p in range(WIDTH * HEIGHT)
                           if a_rgb[3 * p:3 * p + 3] != b_rgb[3 * p:3 * p + 3]]
                samples = [
                    f"({p % WIDTH},{p // WIDTH}) MAME {a_rgb[3 * p:3 * p + 3].hex()} "
                    f"gref {b_rgb[3 * p:3 * p + 3].hex()}"
                    for p in diff_px[:6]
                ]
                first_detail = (frame, len(diff_px), samples)

    print(f"pictures (every {every}): {count} compared (MAME {n_mame}, gref {n_gref}), "
          f"{same} identical, {len(differ_frames)} differ")
    if first_detail:
        frame, npix, samples = first_detail
        print(f"    first diff at frame {frame}: {npix} pixels, e.g. {', '.join(samples)}")
        if len(differ_frames) > 1:
            print(f"    differing frames (first 10): {differ_frames[:10]}")
    return len(differ_frames) == 0 and count > 0


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--frames", type=int, default=600)
    parser.add_argument("--inputs")
    parser.add_argument("--dumps", help="FROM:COUNT, the frames whose states both write")
    parser.add_argument("--pictures", type=int, default=0, metavar="N",
                        help="compare every Nth frame's 320x240 picture pixel for pixel with MAME")
    parser.add_argument("--sound", action="store_true",
                        help="also compare HuC6280 RAM hashes, YM2151 writes, and OKI M6295 writes")
    parser.add_argument("--against", default=str(ROOT / "build" / "bin" / f"gref{EXE}"))
    parser.add_argument("--keep", action="store_true", help="reuse MAME's last run")
    args = parser.parse_args()
    if args.dumps:
        first, count = (int(n) for n in args.dumps.split(":"))
        args.dumps = (first, count)
    OUT.mkdir(parents=True, exist_ok=True)
    if not args.keep:
        run_mame(args.frames, args.inputs, args.dumps, args.pictures, args.sound)
    run_gref(args.against, args.frames, args.inputs, args.dumps, args.pictures, args.sound)
    hashes = compare_lists("frames (state hash, PC)", lines(OUT / "mame_hashes.txt"), lines(OUT / "gref_hashes.txt"))
    compare_lists("IRQs (cycle, PC)", lines(OUT / "mame_irqs.txt"), lines(OUT / "gref_irqs.txt"))
    compare_lists("sound latch (cycle, value)", lines(OUT / "mame_latch.txt"), lines(OUT / "gref_latch.txt"))
    sound_ok = True
    if args.sound:
        sh = compare_lists("HuC6280 RAM (hash, PC)", lines(OUT / "mame_sound.txt"), lines(OUT / "gref_sound.txt"))
        ym_m, ym_g = lines(OUT / "mame_ym.txt"), lines(OUT / "gref_ym.txt")
        ym_d = compare_lists("YM2151 writes (cycle, off, val)", ym_m, ym_g)
        ym_val_d = [i for i in range(min(len(ym_m), len(ym_g))) if ym_m[i][1:] != ym_g[i][1:]]
        if ym_d:
            max_dt = max((abs(int(ym_m[i][0]) - int(ym_g[i][0])) for i in range(min(len(ym_m), len(ym_g)))), default=0)
            print(f"    YM2151 values (ignoring cycle): {len(ym_val_d)} differ, max cycle delta = {max_dt}")
        ok_m, ok_g = lines(OUT / "mame_oki.txt"), lines(OUT / "gref_oki.txt")
        ok_d = compare_lists("OKI M6295 writes (cycle, chip, val)", ok_m, ok_g)
        ok_val_d = [i for i in range(min(len(ok_m), len(ok_g))) if ok_m[i][1:] != ok_g[i][1:]]
        if ok_d:
            max_dt = max((abs(int(ok_m[i][0]) - int(ok_g[i][0])) for i in range(min(len(ok_m), len(ok_g)))), default=0)
            print(f"    OKI values (ignoring cycle): {len(ok_val_d)} differ, max cycle delta = {max_dt}")
        sound_ok = (len(ym_val_d) == 0 and len(ok_val_d) == 0 and len(ym_m) == len(ym_g) and len(ok_m) == len(ok_g))
    pictures_ok = True
    if args.pictures > 0:
        pictures_ok = compare_pictures(OUT / "mame_pictures.bin", OUT / "gref_pictures.bin", args.pictures)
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
    # Exit non-zero if hashes differ (when testing gref) or pictures/sound differ
    sys.exit(0 if (not hashes and pictures_ok and sound_ok) else 1)


if __name__ == "__main__":
    main()
