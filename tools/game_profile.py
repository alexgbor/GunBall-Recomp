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
# the core's modules first: this repository's tools/disassemble.py is a shim of the core's disassemble.py
for folder in (ROOT / "tools", ROOT / "tools" / "core"):
    if str(folder) in sys.path:
        sys.path.remove(str(folder))
sys.path[:0] = [str(ROOT / "tools" / "core"), str(ROOT / "tools")]

import gunball_rom as rom  # noqa: E402,F401  (the program: 1 MB from address 0; 100000-1FFFFF empty sockets)

GAME = "Gun Ball (arcade, Data East 1992)"
ROM_SET_TITLE = "Gun Ball (Japan, gunball)"
CPU = "68000"
BINARY = "gunball"
GUARD = "GUNBALL"
REFERENCE = None            # (the core's kref/s32ref: this game's is its own, tools/reference/gref.cpp)
ANALYSIS = "m68000.analysis"
DISASSEMBLER = "m68000.disassembler"
# 000000-0000FF are the 64 vectors the 68000 uses (reset, exceptions, autovectors, traps); the program's code
# starts right after them, at 000100 (the traps' handler; IRQ 6's at 00015A), where the vectors 64-255 would be
CODE_START = 0x000100
# the whole program runs in supervisor mode (SSP only; checked as M1 reads it)
SUPERVISOR_CODE = [(0x000000, 0x100000)]

# ---- the decompiler (tools/decompile.py: the core's m68000/decompile.py) ----
DECOMPILER = "m68000.decompile"
# The board as the program's C sees it (nitrobal_map in rohga.cpp; an end address is the first byte past). The work
# RAM is two pieces, FEC000-FF3FFF and FF8000-FFFFFF, with the DECO 146's window between them: one area for the
# decompiler, the 146 among the devices
WORK_RAM_AREA = (0xFEC000, 0x1000000)
PROGRAM_AREA = (0x000000, 0x100000)
HARDWARE = [
    (0x200000, 0x204000, "PF1_PF2_DATA"),        # tilegen 1 playfields 1-2 (and mirrors)
    (0x204000, 0x208000, "PF1_PF2_ROWSCROLL"),   # tilegen 1 rowscroll
    (0x208000, 0x210000, "PF3_PF4"),             # tilegen 2 playfields 3-4 and rowscroll
    (0x300000, 0x300010, "PF12_CONTROL"),        # tilegen 1 control
    (0x310000, 0x310010, "PF34_CONTROL"),        # tilegen 2 control
    (0x320000, 0x320006, "PRIORITY_IRQ"),        # 320000 priority / DSW3, 320002 ?, 320004 IRQ 6 ack
    (0x340000, 0x340800, "SPRITE_RAM_1"),        # sprite chip 1 RAM
    (0x350000, 0x350004, "SPRITE_DMA_1"),        # sprite chip 1 DMA
    (0x360000, 0x360800, "SPRITE_RAM_2"),        # sprite chip 2 RAM
    (0x370000, 0x370004, "SPRITE_DMA_2"),        # sprite chip 2 DMA
    (0x380000, 0x382000, "PALETTE"),             # palette RAM
    (0x390000, 0x390010, "PALETTE_DMA"),         # 390000 ?, 390008 palette DMA
    (0xFE0400, 0xFE0402, "BOOT_CTRL"),           # boot writes 0x000D here (unmapped in MAME)
    (0xFF4000, 0xFF8000, "DECO146"),             # protection and I/O: inputs, DIPs, the sound latch
]
DEVICE_AREAS = [(start, end) for start, end, _ in HARDWARE]
# Reading the DECO 146 clears its latch flag and swaps its RAM bank on location 0x78 (deco146.cpp): never drop a read
EFFECT_READ_AREAS = [(0xFF4000, 0xFF8000)]
# the board's memories (addresses the code computes into them)
REGIONS = [(0x380000, 0x382000, "PALETTE_RAM"), (0x340000, 0x340800, "SPRITE_RAM_1"),
           (0x360000, 0x360800, "SPRITE_RAM_2"), (0x200000, 0x210000, "PLAYFIELD_RAM")]
# where the main loop waits for its next frame: 00021C's loop (00022A "cmp.w $fec000.l, D0", 000230 "beq $22a")
# waits for the frame counter IRQ 6 counts on (00015A); 0002E0's at 0002EE is the same wait for other callers. With
# the timing model the loop's own blocks count its time and the VBLANK comes in them as on the board
FRAME_WAIT = 0x00022A
# The board's time (the core's m68000/timing.py): every instruction of the C counts its 68000 cycles, the runtime
# keeps the frames by them and takes IRQ 6 between the same two instructions as the 68000 does: the arcade's
# slowdown (needs the core's timing-model branch, CapsLock4284/arcade-decomp)
TIMING_MODEL = True

# the protection's traps: branches into the middle of an instruction, never taken on a working board
# (tools/protection_traps.py), seen by the core's tools as branches to themselves
import protection_traps  # noqa: E402
protection_traps.install()
