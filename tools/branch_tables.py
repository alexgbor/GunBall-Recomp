"""
Name:        branch_tables.py
Description: the program's tables of BRA it calls or jumps into through an indexed register: their slots, and the
             core decompiler taught where such a call goes
Version:     0.1.0
Created:     28-11-2026

license:BSD-3-Clause
Gun Ball calls into tables of 4-byte slots ("lea (TABLE,PC), A6", "move.w (field,A0), D0", "jsr (A6,D0.w)"): each
slot a "bra.w" (6000 dddd) or two NOPs (4E71 4E71: a slot no index uses, running on into the next), the table
ending at the first slot that is neither. The core's decompiler (m68000/function.py, Found.targets) knows the
targets of a call through (An) or (d,An) only; install() adds the indexed one: the slots of the table the LEA right
before it loads. tools/find_branch_tables.py writes the slots into symbols.txt as code, for the analysis to reach.
"""
import struct


def slots(image, base):
    """The slots of the table of BRA at 'base' (their addresses)"""
    found = []
    address = base
    while address + 4 <= len(image):
        first, second = struct.unpack(">HH", image[address:address + 4])
        if first != 0x6000 and (first, second) != (0x4E71, 0x4E71):
            break
        found.append(address)
        address += 4
    return found


def table_before(instructions, address, register, most=8):
    """The address the LEA (d,PC) into 'register' that comes within 'most' instructions before 'address' loads, or
    None (the instructions in between write no other value into it: a LEA is the only writer looked for)"""
    at = address
    for _ in range(most):
        before = next((instructions[start] for start in range(at - 10, at, 2)
                       if start in instructions and start + instructions[start].length == at), None)
        if before is None:
            return None
        if before.mnemonic == "lea" and len(before.operands) == 2 and before.operands[1].reg == register:
            return before.operands[0].value if before.operands[0].mode == "pc_disp" else None
        if any(operand.mode == "areg" and operand.reg == register for operand in before.operands[1:]):
            return None
        at = before.address
    return None


# Indirect jumps through a RAM pointer into a described code table (symbols.txt):
# 00E454 ("jmp (A0)" in 00E428) loads from $FF9060 (always one of the 8 sub-tables of state_handlers_e456:
# 00E456, 00E48E, 00E4C2, 00E52A, 00E5AA, 00E602, 00E622, 00E626) indexed by $FF9064
DISPATCH_TABLES = {
    0x00E454: 0x00E456,
}


def install(image):
    from m68000 import function
    if getattr(function.Found.targets, "branch_tables", False):
        return
    original = function.Found.targets

    def targets(self, address):
        found = original(self, address)
        if not found and address in DISPATCH_TABLES:
            table = DISPATCH_TABLES[address]
            return sorted({entry for entry in self.code_tables.get(table, ()) if entry in self.instructions})
        instruction = self.instructions[address]
        operand = instruction.operands[0] if instruction.operands else None
        if found or operand is None or operand.mode != "index":
            return found
        base = table_before(self.instructions, address, operand.reg)
        if base is None:
            return found
        return sorted(slot + operand.disp for slot in slots(image, base) if slot + operand.disp in self.instructions)

    targets.branch_tables = True
    function.Found.targets = targets
