"""
Name:        disassemble.py
Description: the static analysis of the 68000 program (the core's m68000/analysis.py) and its listing:
             build/listing/gunball.s and build/listing/report.txt
Version:     0.1.0
Created:     27-11-2026

license:BSD-3-Clause
Usage: python tools/disassemble.py [rom folder or .zip] [--trace executed.txt ...]
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import game_profile  # noqa: E402,F401  (first: it puts the core on the path)
from m68000 import analysis  # noqa: E402

if __name__ == "__main__":
    analysis.main()
