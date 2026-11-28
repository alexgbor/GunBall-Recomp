"""
    Name:        tools/h6280/isa.py
    Description: Complete 256-opcode Hudson Soft HuC6280 instruction table (mnemonic, addressing mode,
                 byte length, base cycle count) matching MAME 0.289's src/devices/cpu/h6280/h6280.cpp
    Version:     0.1.0
    Created:     28-11-2026

    license:BSD-3-Clause
"""

from dataclasses import dataclass


@dataclass(frozen=True)
class OpcodeInfo:
    op: int
    mnemonic: str
    mode: str
    length: int
    cycles: int


# Addressing modes:
#   imp   : 1B implied / accumulator
#   imm   : 2B #imm8
#   zpg   : 2B $zz (via MPR1)
#   zpx   : 2B $zz,X
#   zpy   : 2B $zz,Y
#   abs   : 3B $aaaa
#   abx   : 3B $aaaa,X
#   aby   : 3B $aaaa,Y
#   rel   : 2B relative branch (s8)
#   zpi   : 2B ($zz)
#   idx   : 2B ($zz,X)
#   idy   : 2B ($zz),Y
#   ind   : 3B ($aaaa)
#   iax   : 3B ($aaaa,X)
#   zpr   : 3B $zz, rel  (BBRn/BBSn)
#   imz   : 3B #imm8, $zz    (TST)
#   ima   : 4B #imm8, $aaaa  (TST)
#   izx   : 3B #imm8, $zz,X  (TST)
#   iax_t : 4B #imm8, $aaaa,X (TST)
#   blk   : 7B src16, dst16, len16 (TII/TDD/TIN/TIA/TAI)

MODE_LEN = {
    "imp": 1,
    "imm": 2,
    "zpg": 2,
    "zpx": 2,
    "zpy": 2,
    "abs": 3,
    "abx": 3,
    "aby": 3,
    "rel": 2,
    "zpi": 2,
    "idx": 2,
    "idy": 2,
    "ind": 3,
    "iax": 3,
    "zpr": 3,
    "imz": 3,
    "ima": 4,
    "izx": 3,
    "iax_t": 4,
    "blk": 7,
}


def _build_table() -> tuple[OpcodeInfo, ...]:
    raw: dict[int, tuple[str, str, int]] = {
        # x0
        0x00: ("BRK", "imm", 8),  # skips signature byte (2 bytes total)
        0x20: ("JSR", "abs", 7),
        0x40: ("RTI", "imp", 7),
        0x60: ("RTS", "imp", 7),
        0x80: ("BRA", "rel", 4),
        0xA0: ("LDY", "imm", 2),
        0xC0: ("CPY", "imm", 2),
        0xE0: ("CPX", "imm", 2),
        0x10: ("BPL", "rel", 2),
        0x30: ("BMI", "rel", 2),
        0x50: ("BVC", "rel", 2),
        0x70: ("BVS", "rel", 2),
        0x90: ("BCC", "rel", 2),
        0xB0: ("BCS", "rel", 2),
        0xD0: ("BNE", "rel", 2),
        0xF0: ("BEQ", "rel", 2),
        # x1
        0x01: ("ORA", "idx", 7),
        0x21: ("AND", "idx", 7),
        0x41: ("EOR", "idx", 7),
        0x61: ("ADC", "idx", 7),
        0x81: ("STA", "idx", 7),
        0xA1: ("LDA", "idx", 7),
        0xC1: ("CMP", "idx", 7),
        0xE1: ("SBC", "idx", 7),
        0x11: ("ORA", "idy", 7),
        0x31: ("AND", "idy", 7),
        0x51: ("EOR", "idy", 7),
        0x71: ("ADC", "idy", 7),
        0x91: ("STA", "idy", 7),
        0xB1: ("LDA", "idy", 7),
        0xD1: ("CMP", "idy", 7),
        0xF1: ("SBC", "idy", 7),
        # x2
        0x02: ("SXY", "imp", 3),
        0x22: ("SAX", "imp", 3),
        0x42: ("SAY", "imp", 3),
        0x62: ("CLA", "imp", 2),
        0x82: ("CLX", "imp", 2),
        0xA2: ("LDX", "imm", 2),
        0xC2: ("CLY", "imp", 2),
        0xE2: ("NOP", "imp", 2),
        0x12: ("ORA", "zpi", 7),
        0x32: ("AND", "zpi", 7),
        0x52: ("EOR", "zpi", 7),
        0x72: ("ADC", "zpi", 7),
        0x92: ("STA", "zpi", 7),
        0xB2: ("LDA", "zpi", 7),
        0xD2: ("CMP", "zpi", 7),
        0xF2: ("SBC", "zpi", 7),
        # x3
        0x03: ("ST0", "imm", 5),
        0x13: ("ST1", "imm", 5),
        0x23: ("ST2", "imm", 5),
        0x33: ("NOP", "imp", 2),
        0x43: ("TMA", "imm", 4),
        0x53: ("TAM", "imm", 5),
        0x63: ("NOP", "imp", 4),
        0x73: ("TII", "blk", 17),
        0x83: ("TST", "imz", 7),
        0x93: ("TST", "ima", 8),
        0xA3: ("TST", "izx", 7),
        0xB3: ("TST", "iax_t", 8),
        0xC3: ("TDD", "blk", 17),
        0xD3: ("TIN", "blk", 17),
        0xE3: ("TIA", "blk", 17),
        0xF3: ("TAI", "blk", 17),
        # x4
        0x04: ("TSB", "zpg", 6),
        0x24: ("BIT", "zpg", 4),
        0x44: ("BSR", "rel", 8),
        0x64: ("STZ", "zpg", 4),
        0x84: ("STY", "zpg", 4),
        0xA4: ("LDY", "zpg", 4),
        0xC4: ("CPY", "zpg", 4),
        0xE4: ("CPX", "zpg", 4),
        0x14: ("TRB", "zpg", 6),
        0x34: ("BIT", "zpx", 4),
        0x54: ("CSL", "imp", 3),
        0x74: ("STZ", "zpx", 4),
        0x94: ("STY", "zpx", 4),
        0xB4: ("LDY", "zpx", 4),
        0xD4: ("CSH", "imp", 3),
        0xF4: ("SET", "imp", 2),
        # x5
        0x05: ("ORA", "zpg", 4),
        0x25: ("AND", "zpg", 4),
        0x45: ("EOR", "zpg", 4),
        0x65: ("ADC", "zpg", 4),
        0x85: ("STA", "zpg", 4),
        0xA5: ("LDA", "zpg", 4),
        0xC5: ("CMP", "zpg", 4),
        0xE5: ("SBC", "zpg", 4),
        0x15: ("ORA", "zpx", 4),
        0x35: ("AND", "zpx", 4),
        0x55: ("EOR", "zpx", 4),
        0x75: ("ADC", "zpx", 4),
        0x95: ("STA", "zpx", 4),
        0xB5: ("LDA", "zpx", 4),
        0xD5: ("CMP", "zpx", 4),
        0xF5: ("SBC", "zpx", 4),
        # x6
        0x06: ("ASL", "zpg", 6),
        0x26: ("ROL", "zpg", 6),
        0x46: ("LSR", "zpg", 6),
        0x66: ("ROR", "zpg", 6),
        0x86: ("STX", "zpg", 4),
        0xA6: ("LDX", "zpg", 4),
        0xC6: ("DEC", "zpg", 6),
        0xE6: ("INC", "zpg", 6),
        0x16: ("ASL", "zpx", 6),
        0x36: ("ROL", "zpx", 6),
        0x56: ("LSR", "zpx", 6),
        0x76: ("ROR", "zpx", 6),
        0x96: ("STX", "zpy", 4),
        0xB6: ("LDX", "zpy", 4),
        0xD6: ("DEC", "zpx", 6),
        0xF6: ("INC", "zpx", 6),
        # x8
        0x08: ("PHP", "imp", 3),
        0x28: ("PLP", "imp", 4),
        0x48: ("PHA", "imp", 3),
        0x68: ("PLA", "imp", 4),
        0x88: ("DEY", "imp", 2),
        0xA8: ("TAY", "imp", 2),
        0xC8: ("INY", "imp", 2),
        0xE8: ("INX", "imp", 2),
        0x18: ("CLC", "imp", 2),
        0x38: ("SEC", "imp", 2),
        0x58: ("CLI", "imp", 2),
        0x78: ("SEI", "imp", 2),
        0x98: ("TYA", "imp", 2),
        0xB8: ("CLV", "imp", 2),
        0xD8: ("CLD", "imp", 2),
        0xF8: ("SED", "imp", 2),
        # x9
        0x09: ("ORA", "imm", 2),
        0x29: ("AND", "imm", 2),
        0x49: ("EOR", "imm", 2),
        0x69: ("ADC", "imm", 2),
        0x89: ("BIT", "imm", 2),
        0xA9: ("LDA", "imm", 2),
        0xC9: ("CMP", "imm", 2),
        0xE9: ("SBC", "imm", 2),
        0x19: ("ORA", "aby", 5),
        0x39: ("AND", "aby", 5),
        0x59: ("EOR", "aby", 5),
        0x79: ("ADC", "aby", 5),
        0x99: ("STA", "aby", 5),
        0xB9: ("LDA", "aby", 5),
        0xD9: ("CMP", "aby", 5),
        0xF9: ("SBC", "aby", 5),
        # xA
        0x0A: ("ASL", "imp", 2),
        0x2A: ("ROL", "imp", 2),
        0x4A: ("LSR", "imp", 2),
        0x6A: ("ROR", "imp", 2),
        0x8A: ("TXA", "imp", 2),
        0xAA: ("TAX", "imp", 2),
        0xCA: ("DEX", "imp", 2),
        0xEA: ("NOP", "imp", 2),
        0x1A: ("INC", "imp", 2),
        0x3A: ("DEC", "imp", 2),
        0x5A: ("PHY", "imp", 3),
        0x7A: ("PLY", "imp", 4),
        0x9A: ("TXS", "imp", 2),
        0xBA: ("TSX", "imp", 2),
        0xDA: ("PHX", "imp", 3),
        0xFA: ("PLX", "imp", 4),
        # xC
        0x0C: ("TSB", "abs", 7),
        0x2C: ("BIT", "abs", 5),
        0x4C: ("JMP", "abs", 4),
        0x6C: ("JMP", "ind", 7),
        0x8C: ("STY", "abs", 5),
        0xAC: ("LDY", "abs", 5),
        0xCC: ("CPY", "abs", 5),
        0xEC: ("CPX", "abs", 5),
        0x1C: ("TRB", "abs", 7),
        0x3C: ("BIT", "abx", 5),
        0x5C: ("NOP", "imp", 2),
        0x7C: ("JMP", "iax", 7),
        0x9C: ("STZ", "abs", 5),
        0xBC: ("LDY", "abx", 5),
        0xDC: ("NOP", "imp", 2),
        0xFC: ("NOP", "imp", 2),
        # xD
        0x0D: ("ORA", "abs", 5),
        0x2D: ("AND", "abs", 5),
        0x4D: ("EOR", "abs", 5),
        0x6D: ("ADC", "abs", 5),
        0x8D: ("STA", "abs", 5),
        0xAD: ("LDA", "abs", 5),
        0xCD: ("CMP", "abs", 5),
        0xED: ("SBC", "abs", 5),
        0x1D: ("ORA", "abx", 5),
        0x3D: ("AND", "abx", 5),
        0x5D: ("EOR", "abx", 5),
        0x7D: ("ADC", "abx", 5),
        0x9D: ("STA", "abx", 5),
        0xBD: ("LDA", "abx", 5),
        0xDD: ("CMP", "abx", 5),
        0xFD: ("SBC", "abx", 5),
        # xE
        0x0E: ("ASL", "abs", 7),
        0x2E: ("ROL", "abs", 7),
        0x4E: ("LSR", "abs", 7),
        0x6E: ("ROR", "abs", 7),
        0x8E: ("STX", "abs", 5),
        0xAE: ("LDX", "abs", 5),
        0xCE: ("DEC", "abs", 7),
        0xEE: ("INC", "abs", 7),
        0x1E: ("ASL", "abx", 7),
        0x3E: ("ROL", "abx", 7),
        0x5E: ("LSR", "abx", 7),
        0x7E: ("ROR", "abx", 7),
        0x9E: ("STZ", "abx", 5),
        0xBE: ("LDX", "aby", 5),
        0xDE: ("DEC", "abx", 7),
        0xFE: ("INC", "abx", 7),
    }

    # x7: RMB0-7 / SMB0-7
    for bit in range(8):
        raw[(bit << 4) | 0x07] = (f"RMB{bit}", "zpg", 7)
        raw[((bit + 8) << 4) | 0x07] = (f"SMB{bit}", "zpg", 7)

    # xB: 2-cycle NOPs
    for hi in range(16):
        raw[(hi << 4) | 0x0B] = ("NOP", "imp", 2)

    # xF: BBR0-7 / BBS0-7 (base 4 cycles before branch taken +4 / not taken +2)
    for bit in range(8):
        raw[(bit << 4) | 0x0F] = (f"BBR{bit}", "zpr", 4)
        raw[((bit + 8) << 4) | 0x0F] = (f"BBS{bit}", "zpr", 4)

    table = []
    for op in range(256):
        mnem, mode, cyc = raw[op]
        table.append(OpcodeInfo(op, mnem, mode, MODE_LEN[mode], cyc))
    return tuple(table)


OPCODES: tuple[OpcodeInfo, ...] = _build_table()
