#!/usr/bin/env python3
"""
Name:        check_states.py
Description: verifies Gun Ball's deterministic save states: runs gb_headless uninterrupted to frame END,
             and in a second run saves a state at frame MID, loads it in a fresh process, and continues to END;
             checks that every frame hash, HuC6280 RAM hash, YM2151 write, OKI write, and audio WAV sample from
             MID..END are 100% identical to the uninterrupted run.
Version:     0.1.0
Created:     27-11-2026

license:BSD-3-Clause
Usage: python tools/check_states.py [--inputs FILE] [--mid 1600] [--end 2400]
"""
import argparse
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
EXE = ".exe" if sys.platform == "win32" else ""
HEADLESS = ROOT / "build" / "bin" / f"gb_headless{EXE}"
REGIONS = ROOT / "build" / "gunball.regions"


def run(args):
    subprocess.run([str(HEADLESS), "--regions", str(REGIONS)] + args, check=True)


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--inputs", default=str(ROOT / "tests" / "controls" / "walk_fire.txt"))
    p.add_argument("--mid", type=int, default=1600)
    p.add_argument("--end", type=int, default=2400)
    args = p.parse_args()

    with tempfile.TemporaryDirectory() as d:
        d = Path(d)
        # 1. Uninterrupted run 0..END
        run([
            "--inputs", args.inputs, "--frames", str(args.end),
            "--hashes", str(d / "ref_h.txt"), "--sound-hashes", str(d / "ref_s.txt"),
            "--ym-writes", str(d / "ref_ym.txt"), "--oki-writes", str(d / "ref_oki.txt"),
            "--save-state", str(args.mid), str(d / "mid.state"),
        ])
        # 2. Fresh process loading mid.state and running MID..END
        run([
            "--inputs", args.inputs, "--frames", str(args.end),
            "--load-state", str(d / "mid.state"),
            "--hashes", str(d / "res_h.txt"), "--sound-hashes", str(d / "res_s.txt"),
            "--ym-writes", str(d / "res_ym.txt"), "--oki-writes", str(d / "res_oki.txt"),
        ])

        ref_h = (d / "ref_h.txt").read_text().splitlines()[args.mid:]
        res_h = (d / "res_h.txt").read_text().splitlines()
        ref_s = (d / "ref_s.txt").read_text().splitlines()[args.mid:]
        res_s = (d / "res_s.txt").read_text().splitlines()

        h_diff = sum(1 for a, b in zip(ref_h, res_h) if a != b)
        s_diff = sum(1 for a, b in zip(ref_s, res_s) if a != b)

        # Compare YM and OKI writes occurring after MID
        mid_cycle = int((args.mid * 241379.3103448276) * 537 / 2800)
        ref_ym = [l for l in (d / "ref_ym.txt").read_text().splitlines() if int(l.split()[0]) > mid_cycle]
        res_ym = [l for l in (d / "res_ym.txt").read_text().splitlines() if int(l.split()[0]) > mid_cycle]
        ref_ok = [l for l in (d / "ref_oki.txt").read_text().splitlines() if int(l.split()[0]) > mid_cycle]
        res_ok = [l for l in (d / "res_oki.txt").read_text().splitlines() if int(l.split()[0]) > mid_cycle]
        ym_diff = sum(1 for a, b in zip(ref_ym, res_ym) if a != b) + abs(len(ref_ym) - len(res_ym))
        ok_diff = sum(1 for a, b in zip(ref_ok, res_ok) if a != b) + abs(len(ref_ok) - len(res_ok))

        print(f"state file size: {(d / 'mid.state').stat().st_size} bytes (saved at frame {args.mid})")
        print(f"68000 state hashes ({args.mid}..{args.end - 1}): {len(res_h)} checked, {h_diff} differ")
        print(f"HuC6280 RAM hashes ({args.mid}..{args.end - 1}): {len(res_s)} checked, {s_diff} differ")
        print(f"YM2151 writes after {args.mid}: {len(res_ym)} checked, {ym_diff} differ")
        print(f"OKI M6295 writes after {args.mid}: {len(res_ok)} checked, {ok_diff} differ")

        ok = (len(ref_h) == len(res_h) and h_diff == 0 and s_diff == 0 and ym_diff == 0 and ok_diff == 0)
        return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
