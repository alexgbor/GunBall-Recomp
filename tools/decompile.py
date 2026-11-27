"""
Name:        decompile.py
Description: runs the shared core's decompile.py (tools/core: arcade-decomp) for Gun Ball: the 68000 program as C in
             src/, with the names of symbols.txt, every block counting its 68000 cycles (the profile's TIMING_MODEL)
Version:     0.1.0
Created:     27-11-2026

license:BSD-3-Clause
The script is the core's; tools/game_profile.py tells it about this game (DECOMPILER: the 68000's driver,
m68000/decompile.py; the board's memory map). Its usage is the core's:
  python tools/decompile.py            src/ (game.h, ram.h, table.c and the functions' files)
  python tools/decompile.py --check    what does not lift
src/ is the game's code translated from the user's own ROM: it is git-ignored and never redistributed.
Same wrapper as DonPachi Recomp's and tmntarcade-decomp's tools/decompile.py.
"""
import runpy
import sys
from pathlib import Path

TOOLS = Path(__file__).resolve().parent
sys.path[:0] = [str(TOOLS / "core"), str(TOOLS)]
sys.argv[0] = str(TOOLS / "core" / "decompile.py")
runpy.run_path(str(TOOLS / "core" / "decompile.py"), run_name="__main__")
