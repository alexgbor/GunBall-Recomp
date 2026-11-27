#!/usr/bin/env python3
"""
Verify the decoded pinout of Gun Ball's priority PROM jn-00.17l (MB7116, 1024 x 4-bit)
and verify gb_headless --accuracy board against --accuracy mame.

Usage:
    python tools/check_prom.py
"""
import argparse
import os
import subprocess
import sys
import tempfile
import zipfile

PROM_PATH_ZIP = "rom/nitrobal.zip"
PROM_NAME = "jn-00.17l"


def prom_model(addr: int) -> int:
    """Analytical priority-stack model of jn-00.17l (docs/accuracy.md)."""
    a9 = (addr >> 9) & 1       # priority reg bit 5: 0 = SPR2 > PF2, 1 = PF2 > SPR2
    a8 = (addr >> 8) & 1       # alpha enable
    a7 = (addr >> 7) & 1       # alpha target: 0 = SPR2, 1 = PF3
    a6 = (addr >> 6) & 1       # /PF2_opaque
    a5 = (addr >> 5) & 1       # /PF3_opaque
    a4 = (addr >> 4) & 1       # /SPR2_opaque
    a3 = (addr >> 3) & 1       # /SPR1_opaque
    s1_pri = (addr >> 1) & 3   # A2:A1 = SPR1 priority 0..3
    s1_bank = addr & 1         # A0 = SPR1 bank (0 -> 4, 1 -> 5)

    if a9 == 0:
        layers = [
            (6, a4 == 0, a8 == 1 and a7 == 0),
            (1, a6 == 0, False),
            (2, a5 == 0, a8 == 1 and a7 == 1),
            (3, True, False),
        ]
    else:
        layers = [
            (1, a6 == 0, False),
            (6, a4 == 0, a8 == 1 and a7 == 0),
            (2, a5 == 0, a8 == 1 and a7 == 1),
            (3, True, False),
        ]

    stack = []
    for idx, lay in enumerate(layers):
        if a3 == 0 and idx == s1_pri:
            stack.append((4 + s1_bank, True, False))
        stack.append(lay)

    alpha = 0
    for code, opaque, is_alpha in stack:
        if not opaque:
            continue
        if is_alpha:
            alpha = 8
            continue
        return code | alpha
    return 3 | alpha


def load_prom() -> bytes:
    if os.path.isfile("build/gunball.regions"):
        data = open("build/gunball.regions", "rb").read()
        at = 4
        while at + 20 <= len(data):
            name = data[at:at + 16].split(b"\x00")[0].decode("ascii", "ignore")
            sz = int.from_bytes(data[at + 16:at + 20], "little")
            if name == "proms" and sz == 1024:
                return data[at + 20:at + 20 + sz]
            at += 20 + sz
    if os.path.isfile(PROM_PATH_ZIP):
        with zipfile.ZipFile(PROM_PATH_ZIP) as z:
            return z.read(PROM_NAME)
    raise FileNotFoundError("Neither build/gunball.regions nor rom/nitrobal.zip found")


def main() -> int:
    ap = argparse.ArgumentParser(description="Check jn-00.17l PROM decoding and Board mode video")
    ap.add_argument("--frames", type=int, default=3600, help="Attract frames to compare MAME vs Board mode")
    ap.add_argument("--every", type=int, default=30, help="Frame sampling stride")
    ap.add_argument("--exe", default="build/bin/gb_headless.exe" if os.name == "nt" else "build/bin/gb_headless")
    args = ap.parse_args()

    prom = load_prom()
    assert len(prom) == 1024, f"expected 1024 bytes, got {len(prom)}"

    diffs = [(a, prom_model(a), prom[a]) for a in range(1024) if prom_model(a) != prom[a]]
    print(f"jn-00.17l analytical model: {1024 - len(diffs)}/1024 match ({len(diffs)} PROM-specific overrides)")
    expected_overrides = [(0x166, 0xC, 0x4), (0x167, 0xD, 0x5)]
    if diffs != expected_overrides:
        print("UNEXPECTED PROM DIFFS:", diffs)
        return 1

    if not os.path.isfile(args.exe):
        print(f"Skipping gb_headless check ({args.exe} not built)")
        return 0

    with tempfile.TemporaryDirectory() as tmp:
        mame_raw = os.path.join(tmp, "mame.raw")
        board_raw = os.path.join(tmp, "board.raw")
        for mode, out in (("mame", mame_raw), ("board", board_raw)):
            subprocess.run(
                [args.exe, "--regions", "build/gunball.regions", "--frames", str(args.frames),
                 "--pictures", out, "--pictures-every", str(args.every), "--accuracy", mode],
                check=True,
            )
        m = open(mame_raw, "rb").read()
        b = open(board_raw, "rb").read()
        fsz = 320 * 240 * 4
        count = len(m) // fsz
        diff_frames = [i * args.every for i in range(count) if m[i * fsz:(i + 1) * fsz] != b[i * fsz:(i + 1) * fsz]]
        print(f"Attract 0..{args.frames - 1} (step {args.every}, {count} frames): {len(diff_frames)} frames differ (MAME vs Board)")
        if diff_frames:
            print("  differing frames:", diff_frames[:20])
    return 0


if __name__ == "__main__":
    sys.exit(main())
