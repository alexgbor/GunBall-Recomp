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
Same wrapper as DonPachi Recomp's and tmntarcade-decomp's tools/decompile.py, with two additions, installed here before the core
runs (tools/core itself is not changed): tools/branch_tables.py teaches the core's decompiler the calls into tables of
BRA through an indexed register, tools/stack_constants.py the stack pointer set from the ROM's reset vector.
"""
import runpy
import sys
from pathlib import Path

TOOLS = Path(__file__).resolve().parent
sys.path[:0] = [str(TOOLS / "core"), str(TOOLS)]

import game_profile  # noqa: E402  (the core's modules after it: game_profile puts tools/core first)
import branch_tables  # noqa: E402
import gunball_adapt  # noqa: E402
import stack_constants  # noqa: E402

PROGRAM = game_profile.rom.build_program(game_profile.rom.load_set(game_profile.ROOT / "rom"))
# the calls into tables of BRA through an indexed register, which the core's decompiler does not follow by itself
branch_tables.install(PROGRAM)
# the stack pointer set from the reset vector, a constant of the ROM
stack_constants.install(PROGRAM)
# split work RAM around DECO 146, reset/IRQ6 entry registers, and 68000 DIVU by constant
gunball_adapt.install()
sys.argv[0] = str(TOOLS / "core" / "decompile.py")
runpy.run_path(str(TOOLS / "core" / "decompile.py"), run_name="__main__")

# Also regenerate the ahead-of-time translated HuC6280 sound program (src/sound_h6280.c)
if "--check" not in sys.argv[1:]:
    from h6280.translate import main as h6280_main
    saved_argv = sys.argv
    try:
        sys.argv = [str(TOOLS / "h6280" / "translate.py")]
        h6280_main()
    finally:
        sys.argv = saved_argv
