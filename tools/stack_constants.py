"""
Name:        stack_constants.py
Description: the stack pointer loaded from the program ROM, for the core's decompiler: a constant, and the same stack
             each time the program sets that constant
Version:     0.1.0
Created:     28-11-2026

license:BSD-3-Clause
Where Gun Ball starts its main loop again it sets the stack pointer from the reset vector, "movea.l $0.w, A7"
(000992, 00033A, 0089F8, 00A340, 074AD8): a read of the program ROM, which holds FFC000 (the reset's stack) there.
The core's decompiler (decompiler/stack.py, slots) follows a stack pointer set to a constant, each such setting a
fresh range of slots, but not one read from memory. install() changes two things before its stack analysis runs:
  - in each block, a 32-bit read of a constant address in the program ROM that goes into the stack pointer is the
    constant the ROM holds there (the read stays in the C, the instruction and its cycles unchanged: only what the
    stack analysis sees changes);
  - the same constant is the same stack every time (the main loop at 000992 is reached with SP set to FFC000 from
    several places, and those ways meet), and in the reset's function, which starts with the reset's stack, the
    reset's stack is its own start (offset 0).
The second is one line of slots() changed as it is loaded (its source, checked to be the core's as expected):
tools/core is not edited.
"""
import inspect
import textwrap

from v60 import ir

FRESH_STACK_LINES = """                    stacks += 1    # the code's own stack: a fresh range of slots
                    new = NEW_STACK * stacks
"""
SAME_STACK_LINES = """                    stacks = 1    # the code's own stack (stack_constants.py: the same for the same value)
                    new = gunball_stack_offset(function, statement.value.value)
"""


def install(image):
    from decompiler import cpu, stack
    from m68000.function import key
    if getattr(stack.slots, "stack_constants", False):
        return
    reset_stack = int.from_bytes(image[0:4], "big")
    reset_entry = key(int.from_bytes(image[4:8], "big"))

    def stack_offset(function, value):
        """Where the code's stack at 'value' is in the function's slots"""
        if value == reset_stack and function.entry == reset_entry:
            return 0
        return stack.NEW_STACK

    source = textwrap.dedent(inspect.getsource(stack.slots))
    if FRESH_STACK_LINES not in source:
        raise SystemExit("tools/stack_constants.py: the core's decompiler/stack.py slots() is not as expected")
    source = source.replace(FRESH_STACK_LINES, SAME_STACK_LINES)
    namespace = dict(vars(stack))
    namespace["gunball_stack_offset"] = stack_offset
    exec(compile(source, stack.__file__, "exec"), namespace)
    same_stack_slots = namespace["slots"]

    def rom_value(node):
        if (isinstance(node, ir.Load) and node.bits == 32 and isinstance(node.address, ir.Const)
                and node.address.value + 4 <= len(image)):
            address = node.address.value
            return int.from_bytes(image[address:address + 4], "big")
        return None

    def slots(function):
        for block in function.blocks.values():
            read = {}
            for index, statement in enumerate(block.statements):
                if isinstance(statement, ir.SetTemp):
                    value = rom_value(statement.value)
                    if value is not None:
                        read[statement.temp.name] = value
                elif (isinstance(statement, ir.SetReg) and statement.index == cpu.current.sp
                      and isinstance(statement.value, ir.Temp) and statement.value.name in read):
                    block.statements[index] = ir.SetReg(statement.index, ir.const(read[statement.value.name]))
        return same_stack_slots(function)

    slots.stack_constants = True
    stack.slots = slots
