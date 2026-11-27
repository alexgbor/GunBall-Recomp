"""
Name:        stack_constants.py
Description: adapts the core's decompiler/stack.py for Gun Ball without editing tools/core:
             - stack pointer loaded from the program ROM (movea.l $0.w, A7 -> FFC000), same stack for same constant
             - single-register pushes/pops via -(A7)/(A7)+ (the core's stack.slots forgets to pass 'temps' to
               offset_of/slot_reader, leaving 'stack_address' markers in 141 functions)
             - 32-bit pushes lifted as two 16-bit half-word stores joined into one 32-bit slot (joined_halves) and
               mixed-width 16/32-bit stack slots split into 16-bit slots (split_mixed_slots), after DonPachi Recomp's
               tools/call_tables.py (BSD-3-Clause)
Version:     0.2.0
Created:     28-11-2026

license:BSD-3-Clause
"""
import dataclasses

from v60 import ir


def joined_halves(statements):
    """Two consecutive 16-bit SetStack of the low half (offset+2) and high half (offset) of a 32-bit value
    (from 'move.l X, -(A7)' in m68000/lift.py) joined into one 32-bit SetStack at offset."""
    def half(value):
        if not (isinstance(value, ir.Op) and value.name == "trunc" and value.bits == 16):
            return None
        inner = value.args[0]
        if (isinstance(inner, ir.Op) and inner.name == "shr"
                and isinstance(inner.args[1], ir.Const) and inner.args[1].value == 16
                and inner.args[0].bits == 32):
            return inner.args[0], False
        return (inner, True) if inner.bits == 32 else None

    joined = []
    index = 0
    while index < len(statements):
        first = statements[index]
        second = statements[index + 1] if index + 1 < len(statements) else None
        if (isinstance(first, ir.SetStack) and isinstance(second, ir.SetStack)
                and first.bits == second.bits == 16 and first.offset == second.offset + 2):
            low, high = half(first.value), half(second.value)
            value = None
            if low and high and low[1] and not high[1] and low[0] == high[0]:
                value = low[0]
            elif isinstance(first.value, ir.Const) and high and not high[1] and isinstance(high[0], ir.Const):
                value = ir.const((high[0].value & 0xFFFF0000) | (first.value.value & 0xFFFF), 32)
            elif isinstance(first.value, ir.Const) and isinstance(second.value, ir.Const):
                value = ir.const(((second.value.value & 0xFFFF) << 16) | (first.value.value & 0xFFFF), 32)
            if value is not None:
                slot = ir.SetStack(second.offset, value, 32)
                if hasattr(first, "origin"):
                    slot.origin = first.origin
                joined.append(slot)
                index += 2
                continue
        joined.append(first)
        index += 1
    return joined


def split_mixed_slots(function):
    """If a stack slot is accessed at both 32-bit and 16-bit widths, split 32-bit accesses into two 16-bit
    accesses (high word at offset, low word at offset+2) so every slot has a single width."""
    widths = {}
    for block in function.blocks.values():
        for statement in block.statements + [block.end]:
            if isinstance(statement, ir.SetStack):
                widths.setdefault(statement.offset, set()).add(statement.bits)
            for expression in ir.statement_expressions(statement):
                for node in ir.walk(expression):
                    if isinstance(node, ir.Stack):
                        widths.setdefault(node.offset, set()).add(node.bits)

    def words_at(offset):
        return 16 in widths.get(offset, ()) or 16 in widths.get(offset + 2, ())

    longs = {offset for offset, sizes in widths.items() if 32 in sizes and words_at(offset)}
    if not longs:
        return

    def change(node):
        if isinstance(node, ir.Stack) and node.bits == 32 and node.offset in longs:
            high = ir.op("shl", (ir.op("zext", (ir.Stack(node.offset, 16),), 32), ir.const(16, 8)), 32)
            return ir.op("or", (high, ir.op("zext", (ir.Stack(node.offset + 2, 16),), 32)), 32)
        return None

    for block in function.blocks.values():
        statements = []
        for statement in block.statements:
            ir.map_statement(statement, change)
            if isinstance(statement, ir.SetStack) and statement.bits == 32 and statement.offset in longs:
                value = statement.value
                high = ir.SetStack(statement.offset,
                                   ir.op("trunc", (ir.op("shr", (value, ir.const(16, 8)), 32),), 16), 16)
                low = ir.SetStack(statement.offset + 2, ir.op("trunc", (value,), 16), 16)
                for part in (high, low):
                    if hasattr(statement, "origin"):
                        part.origin = statement.origin
                statements += [high, low]
                continue
            statements.append(statement)
        block.statements = statements
        ir.map_statement(block.end, change)


def install(image):
    from decompiler import cpu, stack
    from m68000.function import key
    if getattr(stack.slots, "stack_constants", False):
        return
    reset_stack = int.from_bytes(image[0:4], "big")
    reset_entry = key(int.from_bytes(image[4:8], "big"))

    # Add LEFT_CALLER to the 68000 profile in case any routine returns for its caller too
    left = stack.LEFT_CALLER
    if left not in cpu.M68000.registers:
        cpu.M68000 = dataclasses.replace(
            cpu.M68000,
            registers=cpu.M68000.registers + (left,),
            register_bits={**cpu.M68000.register_bits, left: 32},
            register_names={**cpu.M68000.register_names, left: "left_caller"},
            variable_names={**cpu.M68000.variable_names, left: "left_caller"},
        )

    def stack_offset(function, value):
        if value == reset_stack and function.entry == reset_entry:
            return 0
        return stack.NEW_STACK

    def rom_value(node):
        if (isinstance(node, ir.Load) and node.bits == 32 and isinstance(node.address, ir.Const)
                and node.address.value + 4 <= len(image)):
            address = node.address.value
            return int.from_bytes(image[address:address + 4], "big")
        return None

    def slot_reader(sp, temps):
        def change(node):
            if isinstance(node, ir.Load):
                offset = stack.offset_of(node.address, sp, temps)
                if offset is not None:
                    return ir.Stack(offset, node.bits)
            return None
        return change

    def slots(function):
        # Replace ROM-constant SP loads ("movea.l $0.w, A7") with their constant value for stack tracking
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

        function.exits_caller = False
        stacks = 0
        start = {function.entry: 0}
        pending = [function.entry]
        done = set()
        while pending:
            label = pending.pop()
            if label in done:
                continue
            done.add(label)
            block = function.blocks[label]
            sp = start[label]
            statements = []
            temps = {}
            for statement in block.statements:
                if isinstance(statement, ir.SetTemp):
                    offset = stack.offset_of(statement.value, sp, temps)
                    if offset is not None:
                        temps[statement.temp.name] = offset
                        continue
                if isinstance(statement, ir.SetReg) and statement.index == cpu.current.sp:
                    new = stack.offset_of(statement.value, sp, temps)
                    if new is None:
                        if not isinstance(statement.value, ir.Const):
                            raise stack.StackError(f"{function.name}: SP set to {statement.value}")
                        stacks = 1
                        new = stack_offset(function, statement.value.value)
                    sp = new
                    continue
                if isinstance(statement, ir.Effect) and statement.name == "return_from_interrupt":
                    frame = statement.args[0]
                    if not isinstance(frame, ir.Const):
                        raise stack.StackError(f"{function.name}: RETIS with a computed frame")
                    statements.append(ir.Effect("write_psw", (ir.Stack(sp + 4),)))
                    sp += 8 + frame.value
                    continue
                if isinstance(statement, ir.Store):
                    offset = stack.offset_of(statement.address, sp, temps)
                    if offset is not None:
                        value = ir.rebuild(statement.value, slot_reader(sp, temps))
                        slot = ir.SetStack(offset, value, statement.bits)
                        if hasattr(statement, "origin"):
                            slot.origin = statement.origin
                        statements.append(slot)
                        continue
                ir.map_statement(statement, slot_reader(sp, temps))
                statements.append(statement)
            block.statements = joined_halves(statements)
            ir.map_statement(block.end, slot_reader(sp, temps))

            def opaque(node):
                if isinstance(node, ir.Temp) and node.name in temps:
                    return ir.op("stack_address", (ir.const(temps[node.name] & 0xFFFFFFFF),), cpu.current.address_bits)
                return None

            for statement in block.statements + [block.end]:
                ir.map_statement(statement, opaque)
            if isinstance(block.end, ir.Return) and sp == cpu.current.return_address_bytes:
                function.exits_caller = True
                block.end.leaves_caller = True
            elif isinstance(block.end, (ir.Return, ir.InterruptReturn)) and sp != 0 and sp != stack.NEW_STACK * stacks:
                raise stack.StackError(f"{function.name}: returns with SP {sp:+d} from where it started")
            for successor in block.successors():
                if successor in start and start[successor] != sp:
                    target = function.blocks[successor]
                    if target.statements or not isinstance(target.end, ir.Return):
                        raise stack.StackError(f"{function.name}: SP {start[successor]} and {sp} meet at {successor}")
                    clone = ("return", successor, sp)
                    if clone not in function.blocks:
                        function.blocks[clone] = type(target)(clone, [], ir.Return(), list(target.addresses))
                        function.blocks[clone].end.origin = getattr(target.end, "origin", None)
                    stack.redirect(block.end, successor, clone)
                    successor = clone
                    if successor in start:
                        continue
                start[successor] = sp
                pending.append(successor)
        split_mixed_slots(function)
        return start

    slots.stack_constants = True
    stack.slots = slots
