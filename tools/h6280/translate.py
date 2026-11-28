"""
    Name:        tools/h6280/translate.py
    Description: Disassembles Gun Ball's HuC6280 sound ROM (audiocpu, 64 KB), performs recursive-descent
                 static analysis across executable banks (Bank 0 at 0xE000-0xFFFF and Bank 6 at 0x4000-0x5FFF),
                 and emits cycle-accurate ahead-of-time C into src/sound_h6280.c (git-ignored)
    Version:     0.1.0
    Created:     28-11-2026

    license:BSD-3-Clause
"""

from __future__ import annotations

import argparse
from dataclasses import dataclass
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]
if str(ROOT / "tools") not in sys.path:
    sys.path.insert(0, str(ROOT / "tools"))

import gunball_rom as gr
from h6280.isa import OPCODES, OpcodeInfo


@dataclass(frozen=True)
class Insn:
    bank: int
    vaddr: int
    phys: int
    info: OpcodeInfo
    raw: bytes

    @property
    def next_vaddr(self) -> int:
        return (self.vaddr + self.info.length) & 0xFFFF

    def imm8(self) -> int:
        return self.raw[1]

    def abs16(self) -> int:
        return self.raw[1] | (self.raw[2] << 8)

    def rel_target(self, offset_idx: int = 1) -> int:
        rel = self.raw[offset_idx]
        if rel >= 128:
            rel -= 256
        return (self.next_vaddr + rel) & 0xFFFF

    def format_asm(self) -> str:
        m = self.info.mnemonic
        mode = self.info.mode
        if mode == "imp":
            return m
        if mode == "imm":
            return f"{m} #${self.raw[1]:02X}"
        if mode == "zpg":
            return f"{m} ${self.raw[1]:02X}"
        if mode == "zpx":
            return f"{m} ${self.raw[1]:02X},X"
        if mode == "zpy":
            return f"{m} ${self.raw[1]:02X},Y"
        if mode == "abs":
            return f"{m} ${self.abs16():04X}"
        if mode == "abx":
            return f"{m} ${self.abs16():04X},X"
        if mode == "aby":
            return f"{m} ${self.abs16():04X},Y"
        if mode == "rel":
            return f"{m} ${self.rel_target(1):04X}"
        if mode == "zpi":
            return f"{m} (${self.raw[1]:02X})"
        if mode == "idx":
            return f"{m} (${self.raw[1]:02X},X)"
        if mode == "idy":
            return f"{m} (${self.raw[1]:02X}),Y"
        if mode == "ind":
            return f"{m} (${self.abs16():04X})"
        if mode == "iax":
            return f"{m} (${self.abs16():04X},X)"
        if mode == "zpr":
            return f"{m} ${self.raw[1]:02X}, ${self.rel_target(2):04X}"
        if mode == "imz":
            return f"{m} #${self.raw[1]:02X}, ${self.raw[2]:02X}"
        if mode == "ima":
            a = self.raw[2] | (self.raw[3] << 8)
            return f"{m} #${self.raw[1]:02X}, ${a:04X}"
        if mode == "izx":
            return f"{m} #${self.raw[1]:02X}, ${self.raw[2]:02X},X"
        if mode == "iax_t":
            a = self.raw[2] | (self.raw[3] << 8)
            return f"{m} #${self.raw[1]:02X}, ${a:04X},X"
        if mode == "blk":
            src = self.raw[1] | (self.raw[2] << 8)
            dst = self.raw[3] | (self.raw[4] << 8)
            ln = self.raw[5] | (self.raw[6] << 8)
            return f"{m} ${src:04X}, ${dst:04X}, ${ln:04X}"
        return m


# Known semantic names for key HuC6280 sound driver entry points (addresses only, zero ROM data)
KNOWN_NAMES: dict[int, str] = {
    0x0000: "snd_reset",
    0x00E8: "snd_irq_timer",
    0x0171: "snd_irq2_ym2151",
    0x0204: "snd_irq1_soundlatch",
    0x097A: "snd_dispatch_music_cmd",
    0x150B: "snd_ym2151_wait_ready",
    0x1537: "snd_ym2151_write_reg",
    0x1539: "snd_ym2151_write_addr",
    0x1548: "snd_ym2151_write_data",
    0xC200: "snd_lib_entry_00",
    0xC203: "snd_lib_entry_01",
    0xC206: "snd_lib_entry_02",
    0xC209: "snd_lib_entry_03",
    0xC20C: "snd_lib_entry_04",
    0xC20F: "snd_lib_entry_05",
    0xC212: "snd_lib_entry_06",
    0xC215: "snd_lib_entry_07",
    0xC218: "snd_lib_entry_08",
    0xC21B: "snd_lib_entry_09",
    0xC21E: "snd_lib_entry_10",
    0xC221: "snd_lib_map_banks",
    0xC245: "snd_lib_restore_banks",
    0xC255: "snd_lib_save_banks",
}


def analyze_bank(
    snd: bytes, bank: int, base_vaddr: int, seeds: list[int]
) -> tuple[dict[int, Insn], set[int]]:
    """Recursive-descent decode inside one 8 KB bank; returns (insns_by_phys, func_entry_phys)."""
    rom_base = bank * 0x2000
    insns: dict[int, Insn] = {}
    func_entries: set[int] = set(rom_base + (s - base_vaddr) for s in seeds if base_vaddr <= s < base_vaddr + 0x2000)
    work = list(seeds)

    while work:
        vaddr = work.pop()
        while base_vaddr <= vaddr < base_vaddr + 0x2000:
            phys = rom_base + (vaddr - base_vaddr)
            if phys in insns:
                break
            op = snd[phys]
            info = OPCODES[op]
            if (vaddr - base_vaddr) + info.length > 0x2000:
                break
            raw = snd[phys : phys + info.length]
            insn = Insn(bank=bank, vaddr=vaddr, phys=phys, info=info, raw=raw)
            insns[phys] = insn
            m = info.mnemonic

            if m == "BRA":
                work.append(insn.rel_target(1))
                break
            elif m == "BSR":
                tgt = insn.rel_target(1)
                work.append(tgt)
                if base_vaddr <= tgt < base_vaddr + 0x2000:
                    func_entries.add(rom_base + (tgt - base_vaddr))
            elif info.mode == "rel":
                work.append(insn.rel_target(1))
            elif info.mode == "zpr":
                work.append(insn.rel_target(2))
            elif m == "JSR":
                tgt = insn.abs16()
                if base_vaddr <= tgt < base_vaddr + 0x2000:
                    work.append(tgt)
                    func_entries.add(rom_base + (tgt - base_vaddr))
            elif m == "JMP":
                if info.mode == "abs":
                    tgt = insn.abs16()
                    if base_vaddr <= tgt < base_vaddr + 0x2000:
                        work.append(tgt)
                break
            elif m in ("RTS", "RTI", "BRK"):
                break

            vaddr = insn.next_vaddr

    return insns, func_entries


def analyze_sound_rom(snd: bytes) -> tuple[dict[int, Insn], set[int]]:
    # Bank 0 (0x0000..0x1FFF, logical 0xE000..0xFFFF): vectors + 76-entry music command table at 0xE98B
    vec_irq2 = snd[0x1FF6] | (snd[0x1FF7] << 8)
    vec_irq1 = snd[0x1FF8] | (snd[0x1FF9] << 8)
    vec_timer = snd[0x1FFA] | (snd[0x1FFB] << 8)
    vec_reset = snd[0x1FFE] | (snd[0x1FFF] << 8)
    b0_seeds = [vec_reset, vec_irq2, vec_irq1, vec_timer]
    for i in range(76):
        w = snd[0x098B + 2 * i] | (snd[0x098B + 2 * i + 1] << 8)
        b0_seeds.append(w)

    insns0, funcs0 = analyze_bank(snd, 0, 0xE000, b0_seeds)

    # Bank 6 (0xC000..0xDFFF, logical 0x4000..0x5FFF): 11-entry jump table at 0x4200..0x421E
    b6_seeds = [0x4200 + 3 * i for i in range(11)]
    insns6, funcs6 = analyze_bank(snd, 6, 0x4000, b6_seeds)

    all_insns = {}
    all_insns.update(insns0)
    all_insns.update(insns6)
    all_funcs = funcs0 | funcs6
    return all_insns, all_funcs


def partition_functions(insns: dict[int, Insn], func_entries: set[int]) -> list[tuple[int, list[Insn]]]:
    """Group decoded instructions into contiguous functions sorted by physical address."""
    sorted_phys = sorted(insns.keys())
    # Ensure first instruction of each bank is a function start
    entries = set(p for p in func_entries if p in insns)
    for bank_start in (min(p for p in sorted_phys if p < 0x2000), min(p for p in sorted_phys if p >= 0xC000)):
        entries.add(bank_start)

    # Split whenever we hit a declared entry point OR a gap between banks
    groups: list[tuple[int, list[Insn]]] = []
    cur_start = -1
    cur_list: list[Insn] = []
    prev_bank = -1
    for p in sorted_phys:
        insn = insns[p]
        if p in entries or insn.bank != prev_bank:
            if cur_list:
                groups.append((cur_start, cur_list))
            cur_start = p
            cur_list = [insn]
        else:
            cur_list.append(insn)
        prev_bank = insn.bank
    if cur_list:
        groups.append((cur_start, cur_list))
    return groups


def func_name_for(phys: int) -> str:
    if phys in KNOWN_NAMES:
        return KNOWN_NAMES[phys]
    if phys < 0x2000:
        return f"snd_b0_{0xE000 + phys:04X}"
    bank = phys >> 13
    vaddr = 0x4000 + (phys & 0x1FFF)
    return f"snd_b{bank}_{vaddr:04X}"


def emit_ea_expr(insn: Insn) -> tuple[str, bool]:
    """Return (C expression for effective address, is_zpg_access)."""
    mode = insn.info.mode
    if mode == "zpg":
        return f"0x{insn.raw[1]:02X}u", True
    if mode == "zpx":
        return f"(uint8_t)(0x{insn.raw[1]:02X}u + c->x)", True
    if mode == "zpy":
        return f"(uint8_t)(0x{insn.raw[1]:02X}u + c->y)", True
    if mode == "abs":
        return f"0x{insn.abs16():04X}u", False
    if mode == "abx":
        return f"(uint16_t)(0x{insn.abs16():04X}u + c->x)", False
    if mode == "aby":
        return f"(uint16_t)(0x{insn.abs16():04X}u + c->y)", False
    if mode == "zpi":
        return f"h6280_r16z(c, 0x{insn.raw[1]:02X}u)", False
    if mode == "idx":
        return f"h6280_r16z(c, (uint8_t)(0x{insn.raw[1]:02X}u + c->x))", False
    if mode == "idy":
        return f"(uint16_t)(h6280_r16z(c, 0x{insn.raw[1]:02X}u) + c->y)", False
    raise ValueError(f"Unsupported EA mode {mode}")


def emit_read_expr(insn: Insn) -> str:
    if insn.info.mode == "imm":
        return f"0x{insn.raw[1]:02X}u"
    ea, is_zp = emit_ea_expr(insn)
    return f"h6280_r8z(c, {ea})" if is_zp else f"h6280_r8(c, {ea})"


def emit_insn_c(insn: Insn, local_vaddrs: set[int]) -> list[str]:
    """Emit exact cycle-matched C statements for one HuC6280 instruction."""
    m = insn.info.mnemonic
    mode = insn.info.mode
    cyc = insn.info.cycles
    nxt = insn.next_vaddr
    out: list[str] = []

    def step_end_fallthrough() -> None:
        if nxt in local_vaddrs:
            out.append(f"\tif (h6280_step_end(c, 0x{nxt:04X}u)) return;")
        else:
            out.append(f"\th6280_step_end(c, 0x{nxt:04X}u); return;")

    def step_end_branch(tgt: int) -> str:
        if tgt in local_vaddrs:
            return f"if (h6280_step_end(c, 0x{tgt:04X}u)) return; goto L_{tgt:04X};"
        return f"h6280_step_end(c, 0x{tgt:04X}u); return;"

    out.append(f"L_{insn.vaddr:04X}: /* {insn.vaddr:04X}: {insn.format_asm()} */")
    out.append(f"\tc->ppc = 0x{insn.vaddr:04X}u;")

    # Control flow
    if m == "BRA":
        tgt = insn.rel_target(1)
        out.append("\th6280_clear_t(c); h6280_add_cycles(c, 4);")
        out.append(f"\t{step_end_branch(tgt)}")
        return out

    if m == "BSR":
        tgt = insn.rel_target(1)
        ret = (insn.vaddr + 1) & 0xFFFF  # PC after opcode byte, matching h6280.c line 640
        out.append(f"\th6280_push8(c, 0x{(ret >> 8) & 0xFF:02X}u); h6280_push8(c, 0x{ret & 0xFF:02X}u);")
        out.append("\th6280_add_cycles(c, 8); h6280_clear_t(c);")
        out.append(f"\th6280_step_end(c, 0x{tgt:04X}u); return;")
        return out

    if mode == "rel":
        cond_map = {
            "BPL": "!(c->p & H6280_F_N)",
            "BMI": "(c->p & H6280_F_N)",
            "BVC": "!(c->p & H6280_F_V)",
            "BVS": "(c->p & H6280_F_V)",
            "BCC": "!(c->p & H6280_F_C)",
            "BCS": "(c->p & H6280_F_C)",
            "BNE": "!(c->p & H6280_F_Z)",
            "BEQ": "(c->p & H6280_F_Z)",
        }
        tgt = insn.rel_target(1)
        out.append("\th6280_clear_t(c);")
        out.append(f"\tif ({cond_map[m]}) {{ h6280_add_cycles(c, 4); {step_end_branch(tgt)} }}")
        out.append("\th6280_add_cycles(c, 2);")
        step_end_fallthrough()
        return out

    if mode == "zpr":  # BBR0-7 / BBS0-7
        bit = int(m[3])
        is_set = m.startswith("BBS")
        tgt = insn.rel_target(2)
        zp = insn.raw[1]
        cond = f"(tmp & 0x{1 << bit:02X}u)" if is_set else f"!(tmp & 0x{1 << bit:02X}u)"
        out.append(f"\th6280_add_cycles(c, 4); tmp = h6280_r8z(c, 0x{zp:02X}u); h6280_clear_t(c);")
        out.append(f"\tif ({cond}) {{ h6280_add_cycles(c, 4); {step_end_branch(tgt)} }}")
        out.append("\th6280_add_cycles(c, 2);")
        step_end_fallthrough()
        return out

    if m == "JSR":
        tgt = insn.abs16()
        ret = (nxt - 1) & 0xFFFF
        out.append("\th6280_add_cycles(c, 7); h6280_clear_t(c);")
        out.append(f"\th6280_push8(c, 0x{(ret >> 8) & 0xFF:02X}u); h6280_push8(c, 0x{ret & 0xFF:02X}u);")
        out.append(f"\th6280_step_end(c, 0x{tgt:04X}u); return;")
        return out

    if m == "JMP":
        if mode == "abs":
            tgt = insn.abs16()
            out.append("\th6280_add_cycles(c, 4); h6280_clear_t(c);")
            out.append(f"\t{step_end_branch(tgt)}")
        elif mode == "ind":
            ptr = insn.abs16()
            out.append(f"\th6280_add_cycles(c, 7); ea = h6280_r16_ind(c, 0x{ptr:04X}u); h6280_clear_t(c);")
            out.append("\th6280_step_end(c, ea); return;")
        elif mode == "iax":
            ptr = insn.abs16()
            out.append(f"\th6280_add_cycles(c, 7); ea = h6280_r16_ind(c, (uint16_t)(0x{ptr:04X}u + c->x)); h6280_clear_t(c);")
            out.append("\th6280_step_end(c, ea); return;")
        return out

    if m == "RTS":
        out.append("\th6280_add_cycles(c, 7); h6280_clear_t(c);")
        out.append("\t{ uint8_t lo = h6280_pull8(c), hi = h6280_pull8(c); ea = (uint16_t)((lo | ((uint16_t)hi << 8)) + 1u); }")
        out.append("\th6280_step_end(c, ea); return;")
        return out

    if m == "RTI":
        out.append("\th6280_add_cycles(c, 7); c->p = (uint8_t)(h6280_pull8(c) | H6280_F_B);")
        out.append("\t{ uint8_t lo = h6280_pull8(c), hi = h6280_pull8(c); ea = (uint16_t)(lo | ((uint16_t)hi << 8)); }")
        out.append("\th6280_check_irq_lines(c);")
        out.append("\th6280_step_end(c, ea); return;")
        return out

    if m == "BRK":
        out.append("\th6280_add_cycles(c, 8); h6280_clear_t(c);")
        out.append(f"\th6280_push8(c, 0x{(nxt >> 8) & 0xFF:02X}u); h6280_push8(c, 0x{nxt & 0xFF:02X}u); h6280_push8(c, c->p);")
        out.append("\tc->p = (uint8_t)((c->p & ~H6280_F_D) | H6280_F_I);")
        out.append("\tea = (uint16_t)(h6280_r8(c, 0xFFF6u) | ((uint16_t)h6280_r8(c, 0xFFF7u) << 8));")
        out.append("\th6280_step_end(c, ea); return;")
        return out

    # Block transfers
    if mode == "blk":
        blk_idx = {"TII": 0, "TDD": 1, "TIN": 2, "TIA": 3, "TAI": 4}[m]
        src = insn.raw[1] | (insn.raw[2] << 8)
        dst = insn.raw[3] | (insn.raw[4] << 8)
        ln = insn.raw[5] | (insn.raw[6] << 8)
        out.append(f"\th6280_block_xfer(c, {blk_idx}, 0x{src:04X}u, 0x{dst:04X}u, 0x{ln:04X}u);")
        step_end_fallthrough()
        return out

    # ALU read-only ops (with T-flag support on ORA/AND/EOR/ADC/SBC)
    if m in ("ORA", "AND", "EOR", "ADC", "SBC"):
        fn = m.lower()
        out.append(f"\th6280_add_cycles(c, {cyc}); h6280_op_{fn}(c, {emit_read_expr(insn)});")
    elif m in ("CMP", "CPX", "CPY"):
        reg = {"CMP": "c->a", "CPX": "c->x", "CPY": "c->y"}[m]
        out.append(f"\th6280_add_cycles(c, {cyc}); h6280_op_cmp(c, {reg}, {emit_read_expr(insn)});")
    elif m == "BIT":
        out.append(f"\th6280_add_cycles(c, {cyc}); h6280_op_bit(c, {emit_read_expr(insn)});")
    elif m == "TST":
        imm = insn.raw[1]
        if mode == "imz":
            val = f"h6280_r8z(c, 0x{insn.raw[2]:02X}u)"
        elif mode == "izx":
            val = f"h6280_r8z(c, (uint8_t)(0x{insn.raw[2]:02X}u + c->x))"
        elif mode == "ima":
            a = insn.raw[2] | (insn.raw[3] << 8)
            val = f"h6280_r8(c, 0x{a:04X}u)"
        else:
            a = insn.raw[2] | (insn.raw[3] << 8)
            val = f"h6280_r8(c, (uint16_t)(0x{a:04X}u + c->x))"
        out.append(f"\th6280_add_cycles(c, {cyc}); h6280_op_tst(c, 0x{imm:02X}u, {val});")
    # Loads
    elif m in ("LDA", "LDX", "LDY"):
        reg = {"LDA": "c->a", "LDX": "c->x", "LDY": "c->y"}[m]
        out.append(f"\th6280_add_cycles(c, {cyc}); h6280_clear_t(c); {reg} = {emit_read_expr(insn)}; h6280_set_nz(c, {reg});")
    # Stores
    elif m in ("STA", "STX", "STY", "STZ"):
        val = {"STA": "c->a", "STX": "c->x", "STY": "c->y", "STZ": "0u"}[m]
        ea, is_zp = emit_ea_expr(insn)
        wfn = "h6280_w8z" if is_zp else "h6280_w8"
        out.append(f"\th6280_add_cycles(c, {cyc}); h6280_clear_t(c); {wfn}(c, {ea}, {val});")
    # RMW shifts / inc / dec / tsb / trb
    elif m in ("ASL", "LSR", "ROL", "ROR", "INC", "DEC", "TSB", "TRB"):
        fn = m.lower()
        if mode == "imp":
            out.append(f"\th6280_add_cycles(c, {cyc}); c->a = h6280_op_{fn}(c, c->a);")
        else:
            ea, is_zp = emit_ea_expr(insn)
            rfn = "h6280_r8z" if is_zp else "h6280_r8"
            wfn = "h6280_w8z" if is_zp else "h6280_w8"
            out.append(f"\th6280_add_cycles(c, {cyc}); ea = {ea}; {wfn}(c, ea, h6280_op_{fn}(c, {rfn}(c, ea)));")
    # RMB / SMB
    elif m.startswith("RMB"):
        bit = int(m[3])
        zp = insn.raw[1]
        out.append(f"\th6280_add_cycles(c, 7); h6280_clear_t(c); h6280_w8z(c, 0x{zp:02X}u, (uint8_t)(h6280_r8z(c, 0x{zp:02X}u) & ~0x{1 << bit:02X}u));")
    elif m.startswith("SMB"):
        bit = int(m[3])
        zp = insn.raw[1]
        out.append(f"\th6280_add_cycles(c, 7); h6280_clear_t(c); h6280_w8z(c, 0x{zp:02X}u, (uint8_t)(h6280_r8z(c, 0x{zp:02X}u) | 0x{1 << bit:02X}u));")
    # Bank registers TMA / TAM
    elif m == "TMA":
        out.append(f"\th6280_add_cycles(c, 4); h6280_clear_t(c); h6280_op_tma(c, 0x{insn.raw[1]:02X}u);")
    elif m == "TAM":
        out.append(f"\th6280_add_cycles(c, 5); h6280_clear_t(c); h6280_op_tam(c, 0x{insn.raw[1]:02X}u);")
    # Stack / registers / flags / speed / HuC6280 implied
    elif m == "PHP":
        out.append("\th6280_add_cycles(c, 3); h6280_clear_t(c); h6280_push8(c, c->p);")
    elif m == "PLP":
        out.append("\th6280_add_cycles(c, 4); c->p = (uint8_t)(h6280_pull8(c) | H6280_F_B); h6280_check_irq_lines(c);")
    elif m == "PHA":
        out.append("\th6280_add_cycles(c, 3); h6280_clear_t(c); h6280_push8(c, c->a);")
    elif m == "PLA":
        out.append("\th6280_add_cycles(c, 4); h6280_clear_t(c); c->a = h6280_pull8(c); h6280_set_nz(c, c->a);")
    elif m == "PHX":
        out.append("\th6280_add_cycles(c, 3); h6280_clear_t(c); h6280_push8(c, c->x);")
    elif m == "PLX":
        out.append("\th6280_add_cycles(c, 4); h6280_clear_t(c); c->x = h6280_pull8(c); h6280_set_nz(c, c->x);")
    elif m == "PHY":
        out.append("\th6280_add_cycles(c, 3); h6280_clear_t(c); h6280_push8(c, c->y);")
    elif m == "PLY":
        out.append("\th6280_add_cycles(c, 4); h6280_clear_t(c); c->y = h6280_pull8(c); h6280_set_nz(c, c->y);")
    elif m == "INX":
        out.append("\th6280_add_cycles(c, 2); h6280_clear_t(c); c->x++; h6280_set_nz(c, c->x);")
    elif m == "DEX":
        out.append("\th6280_add_cycles(c, 2); h6280_clear_t(c); c->x--; h6280_set_nz(c, c->x);")
    elif m == "INY":
        out.append("\th6280_add_cycles(c, 2); h6280_clear_t(c); c->y++; h6280_set_nz(c, c->y);")
    elif m == "DEY":
        out.append("\th6280_add_cycles(c, 2); h6280_clear_t(c); c->y--; h6280_set_nz(c, c->y);")
    elif m == "TAX":
        out.append("\th6280_add_cycles(c, 2); h6280_clear_t(c); c->x = c->a; h6280_set_nz(c, c->x);")
    elif m == "TXA":
        out.append("\th6280_add_cycles(c, 2); h6280_clear_t(c); c->a = c->x; h6280_set_nz(c, c->a);")
    elif m == "TAY":
        out.append("\th6280_add_cycles(c, 2); h6280_clear_t(c); c->y = c->a; h6280_set_nz(c, c->y);")
    elif m == "TYA":
        out.append("\th6280_add_cycles(c, 2); h6280_clear_t(c); c->a = c->y; h6280_set_nz(c, c->a);")
    elif m == "TSX":
        out.append("\th6280_add_cycles(c, 2); h6280_clear_t(c); c->x = c->sp; h6280_set_nz(c, c->x);")
    elif m == "TXS":
        out.append("\th6280_add_cycles(c, 2); h6280_clear_t(c); c->sp = c->x;")
    elif m == "CLA":
        out.append("\th6280_add_cycles(c, 2); h6280_clear_t(c); c->a = 0u;")
    elif m == "CLX":
        out.append("\th6280_add_cycles(c, 2); h6280_clear_t(c); c->x = 0u;")
    elif m == "CLY":
        out.append("\th6280_add_cycles(c, 2); h6280_clear_t(c); c->y = 0u;")
    elif m == "SXY":
        out.append("\th6280_add_cycles(c, 3); h6280_clear_t(c); tmp = c->x; c->x = c->y; c->y = tmp;")
    elif m == "SAX":
        out.append("\th6280_add_cycles(c, 3); h6280_clear_t(c); tmp = c->x; c->x = c->a; c->a = tmp;")
    elif m == "SAY":
        out.append("\th6280_add_cycles(c, 3); h6280_clear_t(c); tmp = c->y; c->y = c->a; c->a = tmp;")
    elif m == "CLC":
        out.append("\th6280_add_cycles(c, 2); h6280_clear_t(c); c->p &= (uint8_t)~H6280_F_C;")
    elif m == "SEC":
        out.append("\th6280_add_cycles(c, 2); h6280_clear_t(c); c->p |= H6280_F_C;")
    elif m == "CLI":
        out.append("\th6280_add_cycles(c, 2); h6280_clear_t(c); if (c->p & H6280_F_I) { c->p &= (uint8_t)~H6280_F_I; h6280_check_irq_lines(c); }")
    elif m == "SEI":
        out.append("\th6280_add_cycles(c, 2); h6280_clear_t(c); c->p |= H6280_F_I;")
    elif m == "CLV":
        out.append("\th6280_add_cycles(c, 2); h6280_clear_t(c); c->p &= (uint8_t)~H6280_F_V;")
    elif m == "CLD":
        out.append("\th6280_add_cycles(c, 2); h6280_clear_t(c); c->p &= (uint8_t)~H6280_F_D;")
    elif m == "SED":
        out.append("\th6280_add_cycles(c, 2); h6280_clear_t(c); c->p |= H6280_F_D;")
    elif m == "SET":
        out.append("\th6280_add_cycles(c, 2); c->p |= H6280_F_T;")
    elif m == "CSL":
        out.append("\th6280_add_cycles(c, 3); c->clocks_per_cycle = 4u;")
    elif m == "CSH":
        out.append("\th6280_add_cycles(c, 3); c->clocks_per_cycle = 1u;")
    elif m in ("NOP", "ST0", "ST1", "ST2"):
        out.append(f"\th6280_add_cycles(c, {cyc}); h6280_clear_t(c);")
    else:
        raise ValueError(f"Unhandled HuC6280 mnemonic {m} at {insn.vaddr:04X}")

    step_end_fallthrough()
    return out


def generate_c(insns: dict[int, Insn], func_entries: set[int]) -> str:
    groups = partition_functions(insns, func_entries)
    lines: list[str] = [
        "/* Generated from Gun Ball's HuC6280 sound ROM by tools/h6280/translate.py (do not commit) */",
        '#include "gunball/h6280_ops.h"',
        "#include <stdio.h>",
        "#include <stdlib.h>",
        "",
    ]

    phys_to_fn: dict[int, str] = {}
    for start_phys, glist in groups:
        fname = func_name_for(start_phys)
        local_vaddrs = {i.vaddr for i in glist}
        lines.append(f"static void {fname}(gb_h6280 *c)")
        lines.append("{")
        lines.append("\tuint16_t ea = 0;")
        lines.append("\tuint8_t tmp = 0;")
        lines.append("\t(void)ea; (void)tmp;")
        lines.append("\tswitch (c->pc)")
        lines.append("\t{")
        for insn in glist:
            lines.append(f"\tcase 0x{insn.vaddr:04X}u: goto L_{insn.vaddr:04X};")
            phys_to_fn[insn.phys] = fname
        lines.append("\tdefault: return;")
        lines.append("\t}")
        for insn in glist:
            lines.extend(emit_insn_c(insn, local_vaddrs))
        lines.append("}")
        lines.append("")

    # Top-level AOT slice runner replacing the interpreter in gunball / gb_headless
    lines.extend([
        "int gb_h6280_run(gb_h6280 *c, int cycles)",
        "{",
        "\tif (cycles <= 0)",
        "\t\treturn 0;",
        "",
        "\tconst uint64_t start = c->total_cycles;",
        "\tc->icount = cycles;",
        "",
        "\tif (c->irq_pending == 2)",
        "\t\tc->irq_pending--;",
        "",
        "\tdo",
        "\t{",
        "\t\tconst uint32_t phys = h6280_translate(c, c->pc);",
        "\t\tswitch (phys)",
        "\t\t{",
    ])
    for phys in sorted(phys_to_fn.keys()):
        lines.append(f"\t\tcase 0x{phys:04X}u: {phys_to_fn[phys]}(c); break;")
    lines.extend([
        "\t\tdefault:",
        '\t\t\tfprintf(stderr, "h6280 AOT: unreached phys=0x%05X pc=0x%04X mpr=%02X\\n",',
        "\t\t\t\t(unsigned)phys, (unsigned)c->pc, (unsigned)c->mmr[(c->pc >> 13) & 7u]);",
        "\t\t\tabort();",
        "\t\t}",
        "\t} while (c->icount > 0);",
        "",
        "\treturn (int)(c->total_cycles - start);",
        "}",
        "",
    ])
    return "\n".join(lines)


def generate_listing(insns: dict[int, Insn], func_entries: set[int]) -> str:
    groups = partition_functions(insns, func_entries)
    out: list[str] = []
    for start_phys, glist in groups:
        out.append(f"\n; ---- {func_name_for(start_phys)} (phys 0x{start_phys:04X}) ----")
        for insn in glist:
            hx = " ".join(f"{b:02X}" for b in insn.raw)
            out.append(f"{insn.vaddr:04X} [{insn.phys:04X}]  {hx:<21s}  {insn.format_asm()}")
    return "\n".join(out) + "\n"


def main() -> int:
    ap = argparse.ArgumentParser(description="Translate Gun Ball's HuC6280 sound ROM ahead of time into C")
    ap.add_argument("--rom", default="rom", help="ROM directory containing gunball.zip and nitrobal.zip")
    ap.add_argument("--out", default="src/sound_h6280.c", help="Output C file (git-ignored src/)")
    ap.add_argument("--listing", default="build/listing/sound_h6280.s", help="Optional disassembly listing")
    args = ap.parse_args()

    regs = gr.load_regions([Path(args.rom)])
    snd = regs["audiocpu"]
    insns, func_entries = analyze_sound_rom(snd)
    groups = partition_functions(insns, func_entries)

    out_path = Path(args.out)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(generate_c(insns, func_entries), encoding="utf-8")

    if args.listing:
        lst_path = Path(args.listing)
        lst_path.parent.mkdir(parents=True, exist_ok=True)
        lst_path.write_text(generate_listing(insns, func_entries), encoding="utf-8")

    b0 = sum(1 for i in insns.values() if i.bank == 0)
    b6 = sum(1 for i in insns.values() if i.bank == 6)
    print(f"h6280 AOT: {len(insns)} instructions (bank0={b0}, bank6={b6}) in {len(groups)} C functions -> {out_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
