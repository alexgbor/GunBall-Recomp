"""
Name:        game_profile.py
Description: what the shared core (tools/core: arcade-decomp) needs to know about Gun Ball where its modules ask for
             the game's profile: the repository, the ROM set's program areas, the names its generated files use
Version:     0.1.0
Created:     27-11-2026

license:BSD-3-Clause
The core's 68000 frontend (m68000/) reads more from a profile (the analysis, the timing model, the decompiler's
settings): those are added here as the milestones need them (TODO.md, M1-M2), after DonPachi Recomp's profile.
"""
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools" / "core"))
sys.path.insert(0, str(ROOT / "tools"))

import gunball_rom as rom  # noqa: E402,F401  (the program: 1 MB from address 0; 100000-1FFFFF empty sockets)

GAME = "Gun Ball (arcade, Data East 1992)"
ROM_SET_TITLE = "Gun Ball (Japan, gunball)"
CPU = "68000"
BINARY = "gunball"
GUARD = "GUNBALL"
REFERENCE = None            # gref, once it exists (TODO.md, M1)
ANALYSIS = "m68000.analysis"
DISASSEMBLER = "m68000.disassembler"
# 000000-0000FF are the 64 vectors the 68000 uses (reset, exceptions, autovectors, traps); the program's code
# starts right after them, at 000100 (the traps' handler; IRQ 6's at 00015A), where the vectors 64-255 would be
CODE_START = 0x000100
# the whole program runs in supervisor mode (SSP only; checked as M1 reads it)
SUPERVISOR_CODE = [(0x000000, 0x100000)]
