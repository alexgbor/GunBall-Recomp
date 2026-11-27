"""
Name:        protection_traps.py
Description: the program's protection traps, for the core's 68000 tools: a branch into the middle of an instruction
             or to a word that is no instruction is never taken on a working board, and the tools see it go to itself
Version:     0.1.0
Created:     27-11-2026

license:BSD-3-Clause
Gun Ball checks its own program ROM (140 places: "cmpi.b #K, $7xxxx.l" of a byte the ROM holds, every one of them
equal on the set MAME verifies) and the DECO 146's answers (compares of FF4000-FF7FFF, directly or through a
pointer), and on a difference branches into the middle of an instruction, or into words that are no instruction
(ILLEGAL, an invalid addressing mode). The core's analysis stops at a target that does not decode, and its
decompiler wants every branch's target to be code, so install() wraps the core's decoder: such a branch (Bcc, DBcc,
or the BRA of a "beq ok / bra trap") keeps its text and its cycles (a branch costs the same whatever its target) and
its target becomes its own address. Taken, which only a damaged ROM or a failing 146 does, the C would go round the
branch for ever (the board: an illegal instruction's exception, or garbage run) instead. None of the targets is ever
executed in gref's runs (the attract mode and the played scripts, build/executed/), but for the ROM checks', which are
proven never taken (the branch's target can be code reached some other way).
This is how the tools read the code, not a change to it: the C's data reads are the ROM's own bytes.
  python tools/protection_traps.py     finds the branches into the middle of an instruction (BRANCHES_INSIDE)
"""
import sys
from pathlib import Path

if __name__ == "__main__":
    sys.path[:0] = [str(Path(__file__).resolve().parent / "core"), str(Path(__file__).resolve().parent)]
from m68000 import disassembler as dis  # noqa: E402

TRAPS = set()       # the branches to no instruction retargeted so far (their addresses), for the reports
# The traps whose target decodes, but in the middle of an instruction of the code after the branch; or, when the
# branch comes right after a check (a compare or a test), in the middle of any instruction the analysis decodes, or
# in data (no instruction a few on, or ones that cover code gref runs); and every BNE after a CMPI of the ROM with the value it holds (never taken).
# Found by find_inside(), python tools/protection_traps.py. Addresses only
BRANCHES_INSIDE = {
    0x001544, 0x004362, 0x0043AA, 0x00440C, 0x00446A, 0x0044A6, 0x004518, 0x004566, 0x004582, 0x0045A0,
    0x004608, 0x0046A4, 0x00470A, 0x0047CE, 0x004838, 0x004872, 0x004900, 0x00772A, 0x0077F2, 0x008386,
    0x008390, 0x00839A, 0x0083B8, 0x0083D6, 0x0083DE, 0x00841A, 0x00844A, 0x008456, 0x00847A, 0x008486,
    0x008490, 0x00849A, 0x0084B2, 0x0084BE, 0x0084D4, 0x0084DE, 0x0084E8, 0x0084F2, 0x0084FC, 0x008506,
    0x008510, 0x00851A, 0x008524, 0x00852E, 0x008538, 0x008542, 0x00854C, 0x008556, 0x008560, 0x00856A,
    0x008574, 0x00857E, 0x008588, 0x008592, 0x00859C, 0x0085A6, 0x0085B0, 0x0085BA, 0x0085C4, 0x0085CE,
    0x0085D6, 0x0085DE, 0x0085E8, 0x0085F2, 0x0085FC, 0x008606, 0x008772, 0x0087CE, 0x0087DC, 0x0087F6,
    0x00880E, 0x008826, 0x008832, 0x01C556, 0x01C6FC, 0x01C96E, 0x01C9C8, 0x01D1E4, 0x01D482, 0x01D522,
    0x01D5E6, 0x01D772, 0x01D942, 0x01D9B0, 0x01EA1C, 0x01EB58, 0x01EE52, 0x01EEAA, 0x01F22C, 0x01F302,
    0x01F576, 0x01F666, 0x0206E2, 0x02191C, 0x021A06, 0x021ACE, 0x021C7A, 0x021CCC, 0x021D68, 0x021DD4,
    0x022F2A, 0x022F7E, 0x022FBA, 0x022FF6, 0x023032, 0x02306E, 0x0230AA, 0x0230E6, 0x023122, 0x02313A,
    0x02315C, 0x023172, 0x02318C, 0x0231A2, 0x0231DE, 0x02321A, 0x023256, 0x0232A8, 0x0232FA, 0x023352,
    0x02337C, 0x0233BC, 0x0233FC, 0x02343C, 0x02347C, 0x0234BC, 0x0234FC, 0x02353C, 0x02484A, 0x024886,
    0x0248BA, 0x024938, 0x02494E, 0x024964, 0x02497A, 0x02499C, 0x0249B2, 0x0249C8, 0x0249DE, 0x024A0E,
    0x024A2E, 0x024A78, 0x024A8E, 0x024AA4, 0x024AD2, 0x024AE8, 0x024B02, 0x024C16, 0x024C34, 0x024C52,
    0x024C70, 0x024C8E, 0x024CAC, 0x024CCA, 0x024CE8, 0x024D06, 0x024D24, 0x02543A, 0x025708, 0x02574A,
    0x0257AA, 0x0257D6, 0x0258C4, 0x02597C, 0x0259AC, 0x0259D0, 0x025A1C, 0x025A74, 0x025A8C, 0x025ABA,
    0x025BCE, 0x025C32, 0x025C68, 0x0277BA, 0x02E240, 0x02FE04, 0x036052, 0x0367EC, 0x0369DA, 0x0378BC,
    0x04990E, 0x0499A6, 0x04B0EA, 0x04B18C, 0x04B57A, 0x04DD1E, 0x04DE64, 0x04DF00, 0x04DFCA, 0x04DFE8,
    0x04E06C, 0x04E1E2, 0x04E232, 0x04E2C2, 0x04E31E, 0x051ED6, 0x051EF2, 0x051F62, 0x051FBE, 0x051FE0,
    0x0522BC, 0x052504, 0x0525D6, 0x05262C, 0x052734, 0x053054, 0x05371C, 0x053A3E, 0x053A4C, 0x053A6C,
    0x053ACA, 0x053B06, 0x053C14, 0x053C46, 0x053C52, 0x053C82, 0x053CB4, 0x053D0C, 0x053D38, 0x053DC0,
    0x053DD8, 0x053DFA, 0x053E24, 0x053E72, 0x053EAC, 0x053EC4, 0x053ED2, 0x053EE0, 0x055626, 0x05578A,
    0x055956, 0x055976, 0x055A3C, 0x055B7A, 0x055BC0, 0x055C9C, 0x056F84, 0x059B3A, 0x059BB8, 0x059C8A,
    0x059D76, 0x05ADCE, 0x05AE38, 0x05AE86, 0x05AEDC, 0x05AF24, 0x05B08E, 0x05B16A, 0x05B19A, 0x05B242,
    0x05B268, 0x05CE76, 0x05CEB0, 0x05CF32, 0x05CF8E, 0x05CFD2, 0x05D028, 0x05D058, 0x05D0CE, 0x05D138,
    0x05D164, 0x05D194, 0x05D1F2, 0x05D23E, 0x05D2BE, 0x05D34A, 0x05D394, 0x06027A, 0x060478, 0x06401C,
    0x064594, 0x070946, 0x070A2E, 0x0760EA, 0x0761B8, 0x0762EA, 0x0763BA, 0x076418, 0x076AF6, 0x076C00,
    0x076C92, 0x076D4E, 0x076FE8, 0x077086, 0x077FC2, 0x07802A, 0x07809A, 0x0780A4, 0x0780AE, 0x0780CC,
    0x0780EA, 0x0780F2, 0x0780FA, 0x078104, 0x07810E,
}


# The traps whose target is code, but taken would leave the stack unbalanced: after a check of the DECO 146 the branch
# skips a "move.l A0, -(A7)" that a "movea.l (A7)+, A0" further on pops (04E182, 0558F4; 05AFE4, 05B032 and 05B20E
# are the BRA of a "beq ok / bra trap" into code past the push). The C's stack is the 68000's only where the pushes
# and pops pair up, so these are seen as branches to themselves too: never taken on a working board (none of them
# runs in gref's runs; the decompiler's stack analysis finds them: "SP 0 and -4 meet", "returns with SP +8")
STACK_TRAPS = {0x04E182, 0x0558F4, 0x05AFE4, 0x05B032, 0x05B20E}


def is_trap_kind(instruction):
    """A branch a trap can be: a Bcc or DBcc, or a BRA (the traps that read "beq ok / bra trap")"""
    return instruction.target is not None and (
        instruction.flow == dis.FLOW_BRANCH and instruction.condition is not None
        or instruction.flow == dis.FLOW_JUMP and instruction.mnemonic == "bra")


def install():
    if getattr(dis.decode, "protection_traps", False):
        return
    original = dis.decode

    def decode(mem, address):
        instruction = original(mem, address)
        if (is_trap_kind(instruction) and instruction.target != instruction.address
                and (address in BRANCHES_INSIDE or address in STACK_TRAPS
                     or original(mem, instruction.target).flow == dis.FLOW_INVALID)):
            instruction.target = instruction.address
            TRAPS.add(instruction.address)
        return instruction

    decode.protection_traps = True
    decode.__wrapped__ = original
    dis.decode = decode


def lands_inside(mem, branch):
    """True when the branch goes forward into the middle of an instruction of the code that follows it in a straight
    line (decoded from the branch on, up to 128 bytes, stopping at a jump, a return or a word that is no
    instruction): what the traps do, and the program's own code never does"""
    target = branch.target
    if target <= branch.address or target > branch.address + 128:
        return False
    address = branch.address + branch.length
    while address < target:
        instruction = dis.decode.__wrapped__(mem, address)
        if instruction.flow == dis.FLOW_INVALID:
            return False
        if address < target < address + instruction.length:
            return True
        if instruction.flow in (dis.FLOW_JUMP, dis.FLOW_RETURN):
            return False
        address += instruction.length
    return False


def runs_into_invalid(mem, address, most=8):
    """True when the code from 'address' comes to a word that is no instruction within 'most' instructions, before
    any jump or return: data, not code"""
    for _ in range(most):
        instruction = dis.decode.__wrapped__(mem, address)
        if instruction.flow == dis.FLOW_INVALID:
            return True
        if instruction.flow in (dis.FLOW_JUMP, dis.FLOW_RETURN):
            return False
        address += instruction.length
    return False


def rom_check_never_taken(image, instructions, branch):
    """True when the branch is a BNE right after a CMPI of a byte or word of the program ROM with the value the ROM
    holds there: never taken, as the ROM does not change (the check of an intact program)"""
    if branch.condition != "ne":
        return False
    before = previous(instructions, branch.address)
    if before is None or before.mnemonic != "cmpi" or before.size not in ("b", "w") or len(before.operands) != 2:
        return False
    immediate, place = before.operands
    if immediate.mode != "immediate" or place.mode not in ("abs_long", "abs_short"):
        return False
    address = place.value & 0xFFFFFF
    if address + 2 > len(image):
        return False
    held = image[address] if before.size == "b" else image[address] << 8 | image[address + 1]
    return held == immediate.value & (0xFF if before.size == "b" else 0xFFFF)


def runs_over_code(mem, address, executed, most=8):
    """True when the code from 'address' covers, in the middle of one of its first 'most' instructions, an address gref
    executes: the real code is aligned otherwise, and 'address' is in data before it"""
    for _ in range(most):
        instruction = dis.decode.__wrapped__(mem, address)
        if instruction.flow == dis.FLOW_INVALID:
            return False
        if any(inside in executed for inside in range(address + 2, address + instruction.length, 2)):
            return True
        if instruction.flow in (dis.FLOW_JUMP, dis.FLOW_RETURN):
            return False
        address += instruction.length
    return False


def checked_place(instruction):
    """True when the instruction is a check: a compare or a test (of the ROM, of the DECO 146 directly or through a
    pointer to it, as the traps do)"""
    return instruction is not None and instruction.mnemonic in ("cmpi", "cmp", "cmpa", "cmpm", "tst", "btst")


def previous(instructions, address):
    """The instruction that ends where 'address' starts, if one does"""
    for start in range(address - 10, address, 2):
        if start in instructions and start + instructions[start].length == address:
            return instructions[start]
    return None


def after_check(instructions, branch):
    """True when the branch comes right after a check of the ROM or the 146 (a BRA: after a conditional branch that
    comes right after one)"""
    before = previous(instructions, branch.address)
    if branch.mnemonic == "bra":
        if before is None or before.flow != dis.FLOW_BRANCH or before.condition is None:
            return False
        before = previous(instructions, before.address)
    return checked_place(before)


def find_inside(image, symbols, executed=frozenset()):
    """The traps whose target decodes, but falls in the middle of an instruction of the code after the branch: every
    such branch the analysis reaches, until no more are found (each round's retargeting lets the analysis reach
    more of the program, never less: the set only grows)"""
    from m68000 import analysis
    install()
    mem = dis.FlatMemory(image)
    found = set()
    for round_number in range(1, 9):
        BRANCHES_INSIDE.clear()
        BRANCHES_INSIDE.update(found)
        result = analysis.Analysis(image, symbols)
        result.run()
        instructions = result.instructions
        covered = set()
        for start, instruction in instructions.items():
            covered.update(range(start + 2, start + instruction.length, 2))
        now = set(found)
        for address in instructions:
            original = dis.decode.__wrapped__(mem, address)
            if not is_trap_kind(original):
                continue
            if rom_check_never_taken(image, instructions, original):
                now.add(address)    # (proven: the ROM holds the value compared)
            elif original.target not in executed and (lands_inside(mem, original) or (
                    after_check(instructions, original) and (
                    original.target in covered or runs_into_invalid(mem, original.target)
                    or runs_over_code(mem, original.target, executed)))):
                # (the shapes of a trap; a target gref has executed is code the program goes to: the game also hides
                # an instruction inside another on purpose, 05D0F4's BNE into 05D0FE, and a loop's branch can look
                # like a trap where a false decode covers its target, 00150A's)
                now.add(address)
        print(f"round {round_number}: {len(now)}", file=sys.stderr)
        if now == found:
            return sorted(found)
        found = now
    raise SystemExit("protection_traps.find_inside: the set still grows after 8 rounds")


if __name__ == "__main__":
    import game_profile    # (installs the module as protection_traps: its sets are the ones the decoder reads)
    import protection_traps
    from m68000 import analysis
    root = game_profile.ROOT
    image = game_profile.rom.build_program(game_profile.rom.load_set(root / "rom"))
    executed = set()
    for trace in (root / "build" / "executed").glob("*.txt"):
        if "jumps" not in trace.name:
            executed.update(int(line, 16) for line in trace.read_text().splitlines()
                            if line.strip() and not line.startswith("#"))
    if not executed:
        raise SystemExit("no build/executed/*.txt: gref --executed (the attract mode and the scripts) first")
    branches = protection_traps.find_inside(image, analysis.load_symbols(root / "symbols.txt"), executed)
    print(f"{len(branches)} branches into the middle of an instruction, {len(protection_traps.TRAPS)} to no "
          "instruction")
    print(" ".join(f"0x{address:06X}," for address in branches))
