"""
Name:        gunball_adapt.py
Description: adapts the shared core's 68000 decompiler (tools/core) to Gun Ball's board and conventions without
             editing tools/core: installed by tools/decompile.py before the core runs
Version:     0.2.0
Created:     27-11-2026

license:BSD-3-Clause
What Gun Ball's board or 68000 program needs that the core's defaults do not handle:
  1. Split work RAM (FEC000-FF3FFF and FF8000-FFFFFF), with the DECO 146 protection/I/O window (FF4000-FF7FFF) in
     the middle: memory.work_ram, pointers.in_work_ram and m68000.decompile.in_work_ram exclude FF4000-FF7FFF so
     DECO 146 accesses stay on the bus (io_read/io_write) instead of being treated as RAM variables.
  2. Vector handlers that read a register before writing it: the reset entry (077C90: "move.w D0, $200000.l", where
     the 68000 starts with registers zeroed) and the VBLANK IRQ 6 handler (00015A: "move.w D0, $390008.l" triggers the
     palette DMA, which ignores the written data, before saving D0-D7/A0-A6 at 00017C). Initializing D0-D7/A0-A6 and
     flags to 0 at entry of those two handlers lets them take no parameters in C (same idiom as DonPachi Recomp's
     tools/call_tables.py).
  3. Halt exception handlers (000100, 00010A..000152: "nop; nop; stop #$2700"): STOP with SR=$2700 masks all
     interrupts and halts forever, so it never falls through to the next vector handler (which would chain into
     00015A) and never returns to an exception caller (divu.w calling vector 5 at 000122). Ending those handlers
     without tail calls and turning their exception callers' return into a non-returning loop (same as DonPachi
     Recomp's never_back()) keeps every vector handler void(void).
  4. DIVU by a constant: keep helper:divu as m68k_divu instead of folding to C division (V60 rule in
     decompiler/expressions.py), preserving the 68000's remainder in the high word and overflow semantics
     (00221C: "divu.w #$3, D0"; same fix as DonPachi Recomp's tools/call_tables.py).
"""
from decompiler.function import Block
from v60 import ir

# Handlers whose entry reads a register before setting it (reset 077C90, IRQ 6 00015A)
ZERO_ENTRY_HANDLERS = {0x077C90, 0x00015A}
# Exception handlers that execute "nop; nop; stop #$2700" and never return or fall through
STOP_HANDLERS = {0x000100, 0x00010A, 0x000112, 0x00011A, 0x000122, 0x00012A,
                 0x000132, 0x00013A, 0x000142, 0x00014A, 0x000152}
# Attract-demo stack unwind: 067BA2..067BAA loads SSP ($0.w) - 4 into A7 and executes RTS, returning straight to
# 0009BE (the return address pushed by 0009B8 "jsr $67a8c.l" right after 000992 "movea.l $0.w, A7").
UNWIND_MOVE = 0x067BA8
UNWIND_RTS = 0x067BAA
UNWIND_TARGET = 0x0009BE


def is_work_ram(address):
    address &= 0xFFFFFF
    return (0xFEC000 <= address < 0xFF4000) or (0xFF8000 <= address < 0x1000000)


def never_back(built):
    """An exception block calling a STOP_HANDLERS crash stub never returns: loop forever after the call so
    dataflow does not treat post-divu live registers as outputs of the handler."""
    for label, block in list(built.blocks.items()):
        if not (isinstance(label, tuple) and label[0] == "exception" and isinstance(block.end, ir.Goto)):
            continue
        calls = [statement for statement in block.statements if isinstance(statement, ir.Call)]
        if not calls or calls[-1].target is None or (calls[-1].target & 0xFFFFFF) not in STOP_HANDLERS:
            continue
        never = ("never", label[1])
        origin = getattr(block.end, "origin", None)
        block.end = ir.Goto(never)
        block.end.origin = origin
        if never not in built.blocks:
            stay = Block(never, [], ir.Goto(never))
            stay.end.origin = origin
            built.blocks[never] = stay


def install():
    from decompiler import expressions, memory, pointers
    from m68000 import decompile as m68k_decompile
    from m68000 import function, lift

    if getattr(function.Builder.build, "gunball_adapt", False):
        return

    # 1. Exclude the DECO 146 window (FF4000-FF7FFF) from work RAM in memory, pointers, and join_long_writes
    memory.work_ram = is_work_ram
    pointers.in_work_ram = is_work_ram

    original_in_work_ram = m68k_decompile.in_work_ram

    def in_work_ram(hit, address):
        if hit is None:
            start, constant = m68k_decompile.split_address(address)
            return start is None and is_work_ram(constant)
        if hit[0] == "global":
            start, constant = m68k_decompile.split_address(hit[1])
            return start is None and is_work_ram(constant)
        return original_in_work_ram(hit, address)

    m68k_decompile.in_work_ram = in_work_ram

    # 2 & 3. Zero registers/flags on entry of reset/IRQ6, stop STOP_HANDLERS from falling through or returning,
    # and lift 067BA8..067BAA's attract-demo stack unwind as a tail call to 0009BE (keeping its exact 4 + 16 cycles)
    original_lift = function.Builder.lift

    def lift_hook(self, function_object, block, instruction):
        address = instruction.address
        if address == UNWIND_MOVE:
            return None    # (movea.l D0, A7: no-op on C's stack; time_blocks still counts its 4 cycles)
        if address == UNWIND_RTS:
            block.end = ir.TailCall(UNWIND_TARGET)
            return None    # (rts to 0009BE; time_blocks still counts its 16 cycles)
        return original_lift(self, function_object, block, instruction)

    function.Builder.lift = lift_hook

    original_build = function.Builder.build

    def build(self, entry):
        built = original_build(self, entry)
        never_back(built)
        if entry in STOP_HANDLERS:
            for block in built.blocks.values():
                if isinstance(block.end, ir.TailCall):
                    origin = getattr(block.end, "origin", None)
                    block.end = ir.Return()
                    if origin is not None:
                        block.end.origin = origin
        if entry in ZERO_ENTRY_HANDLERS:
            start = [ir.SetReg(index, ir.const(0)) for index in range(15)]
            start += [ir.SetFlag(name, ir.const(0, 1)) for name in lift.FLAGS]
            for statement in start:
                statement.origin = entry
            built.blocks[built.entry].statements[:0] = start
        return built

    build.gunball_adapt = True
    function.Builder.build = build

    # 4. Keep 68000 DIVU by a constant as m68k_divu (remainder + overflow)
    original_simplify_one = expressions.simplify_one

    def simplify_one(node):
        if isinstance(node, ir.Op) and node.name == "helper:divu":
            return None
        return original_simplify_one(node)

    expressions.simplify_one = simplify_one
