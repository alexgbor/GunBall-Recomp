/*
    Name:        h6280.c
    Description: Reference HuC6280 opcode interpreter (linked ONLY into gref for verification against MAME 0.289;
                 gunball and gb_headless link the ahead-of-time translated src/sound_h6280.c instead)
    Version:     0.2.0
    Created:     27-11-2026

    license:BSD-3-Clause
    After MAME 0.289's src/devices/cpu/h6280/h6280.cpp (BSD-3-Clause, Bryan McPhail).
*/
#include "gunball/h6280_ops.h"

static inline uint8_t fetch8(gb_h6280 *c)
{
	const uint8_t v = gb_h6280_bus_read21(c, h6280_translate(c, c->pc));
	c->pc++;
	return v;
}

static inline uint16_t ea_zpg(gb_h6280 *c) { return (uint16_t)fetch8(c); }
static inline uint16_t ea_zpx(gb_h6280 *c) { return (uint16_t)(uint8_t)(fetch8(c) + c->x); }
static inline uint16_t ea_zpy(gb_h6280 *c) { return (uint16_t)(uint8_t)(fetch8(c) + c->y); }

static inline uint16_t ea_abs(gb_h6280 *c)
{
	const uint8_t lo = fetch8(c);
	const uint8_t hi = fetch8(c);
	return (uint16_t)(lo | ((uint16_t)hi << 8));
}

static inline uint16_t ea_abx(gb_h6280 *c) { return (uint16_t)(ea_abs(c) + c->x); }
static inline uint16_t ea_aby(gb_h6280 *c) { return (uint16_t)(ea_abs(c) + c->y); }
static inline uint16_t ea_zpi(gb_h6280 *c) { return h6280_r16z(c, (uint16_t)fetch8(c)); }
static inline uint16_t ea_idx(gb_h6280 *c) { return h6280_r16z(c, (uint16_t)(uint8_t)(fetch8(c) + c->x)); }
static inline uint16_t ea_idy(gb_h6280 *c) { return (uint16_t)(h6280_r16z(c, (uint16_t)fetch8(c)) + c->y); }
static inline uint16_t ea_ind(gb_h6280 *c) { return h6280_r16_ind(c, ea_abs(c)); }
static inline uint16_t ea_iax(gb_h6280 *c) { return h6280_r16_ind(c, (uint16_t)(ea_abs(c) + c->x)); }

static inline void do_bra(gb_h6280 *c, int cond)
{
	h6280_clear_t(c);
	if (cond)
	{
		h6280_add_cycles(c, 4);
		const int8_t rel = (int8_t)fetch8(c);
		c->pc = (uint16_t)(c->pc + rel);
	}
	else
	{
		c->pc++;
		h6280_add_cycles(c, 2);
	}
}

static void exec_block_xfer(gb_h6280 *c, int mode)
{
	const uint16_t from = h6280_r16(c, c->pc);
	const uint16_t to   = h6280_r16(c, (uint16_t)(c->pc + 2u));
	const uint16_t len  = h6280_r16(c, (uint16_t)(c->pc + 4u));
	c->pc = (uint16_t)(c->pc + 6u);
	h6280_block_xfer(c, mode, from, to, len);
}

static void exec_op(gb_h6280 *c, uint8_t op)
{
	uint16_t ea;
	uint8_t imm, tmp;

	switch (op)
	{
	/* x0 */
	case 0x00:
		h6280_add_cycles(c, 8); h6280_clear_t(c); c->pc++;
		h6280_push8(c, (uint8_t)(c->pc >> 8)); h6280_push8(c, (uint8_t)c->pc); h6280_push8(c, c->p);
		c->p = (uint8_t)((c->p & ~H6280_F_D) | H6280_F_I);
		c->pc = (uint16_t)(h6280_r8(c, H6280_VEC_IRQ2) | ((uint16_t)h6280_r8(c, H6280_VEC_IRQ2 + 1) << 8));
		break;
	case 0x20:
		h6280_add_cycles(c, 7); ea = ea_abs(c); h6280_clear_t(c); c->pc--;
		h6280_push8(c, (uint8_t)(c->pc >> 8)); h6280_push8(c, (uint8_t)c->pc); c->pc = ea;
		break;
	case 0x40:
		h6280_add_cycles(c, 7); c->p = (uint8_t)(h6280_pull8(c) | H6280_F_B);
		{ uint8_t lo = h6280_pull8(c), hi = h6280_pull8(c); c->pc = (uint16_t)(lo | ((uint16_t)hi << 8)); }
		h6280_check_irq_lines(c);
		break;
	case 0x60:
		h6280_add_cycles(c, 7); h6280_clear_t(c);
		{ uint8_t lo = h6280_pull8(c), hi = h6280_pull8(c); c->pc = (uint16_t)((lo | ((uint16_t)hi << 8)) + 1u); }
		break;
	case 0x80: do_bra(c, 1); break;
	case 0xa0: h6280_add_cycles(c, 2); h6280_clear_t(c); c->y = fetch8(c); h6280_set_nz(c, c->y); break;
	case 0xc0: h6280_add_cycles(c, 2); h6280_op_cmp(c, c->y, fetch8(c)); break;
	case 0xe0: h6280_add_cycles(c, 2); h6280_op_cmp(c, c->x, fetch8(c)); break;

	case 0x10: do_bra(c, !(c->p & H6280_F_N)); break;
	case 0x30: do_bra(c, (c->p & H6280_F_N) != 0); break;
	case 0x50: do_bra(c, !(c->p & H6280_F_V)); break;
	case 0x70: do_bra(c, (c->p & H6280_F_V) != 0); break;
	case 0x90: do_bra(c, !(c->p & H6280_F_C)); break;
	case 0xb0: do_bra(c, (c->p & H6280_F_C) != 0); break;
	case 0xd0: do_bra(c, !(c->p & H6280_F_Z)); break;
	case 0xf0: do_bra(c, (c->p & H6280_F_Z) != 0); break;

	/* x1 */
	case 0x01: h6280_add_cycles(c, 7); h6280_op_ora(c, h6280_r8(c, ea_idx(c))); break;
	case 0x21: h6280_add_cycles(c, 7); h6280_op_and(c, h6280_r8(c, ea_idx(c))); break;
	case 0x41: h6280_add_cycles(c, 7); h6280_op_eor(c, h6280_r8(c, ea_idx(c))); break;
	case 0x61: h6280_add_cycles(c, 7); h6280_op_adc(c, h6280_r8(c, ea_idx(c))); break;
	case 0x81: h6280_add_cycles(c, 7); h6280_clear_t(c); h6280_w8(c, ea_idx(c), c->a); break;
	case 0xa1: h6280_add_cycles(c, 7); h6280_clear_t(c); c->a = h6280_r8(c, ea_idx(c)); h6280_set_nz(c, c->a); break;
	case 0xc1: h6280_add_cycles(c, 7); h6280_op_cmp(c, c->a, h6280_r8(c, ea_idx(c))); break;
	case 0xe1: h6280_add_cycles(c, 7); h6280_op_sbc(c, h6280_r8(c, ea_idx(c))); break;

	case 0x11: h6280_add_cycles(c, 7); h6280_op_ora(c, h6280_r8(c, ea_idy(c))); break;
	case 0x31: h6280_add_cycles(c, 7); h6280_op_and(c, h6280_r8(c, ea_idy(c))); break;
	case 0x51: h6280_add_cycles(c, 7); h6280_op_eor(c, h6280_r8(c, ea_idy(c))); break;
	case 0x71: h6280_add_cycles(c, 7); h6280_op_adc(c, h6280_r8(c, ea_idy(c))); break;
	case 0x91: h6280_add_cycles(c, 7); h6280_clear_t(c); h6280_w8(c, ea_idy(c), c->a); break;
	case 0xb1: h6280_add_cycles(c, 7); h6280_clear_t(c); c->a = h6280_r8(c, ea_idy(c)); h6280_set_nz(c, c->a); break;
	case 0xd1: h6280_add_cycles(c, 7); h6280_op_cmp(c, c->a, h6280_r8(c, ea_idy(c))); break;
	case 0xf1: h6280_add_cycles(c, 7); h6280_op_sbc(c, h6280_r8(c, ea_idy(c))); break;

	/* x2 */
	case 0x02: h6280_add_cycles(c, 3); h6280_clear_t(c); tmp = c->x; c->x = c->y; c->y = tmp; break;
	case 0x22: h6280_add_cycles(c, 3); h6280_clear_t(c); tmp = c->x; c->x = c->a; c->a = tmp; break;
	case 0x42: h6280_add_cycles(c, 3); h6280_clear_t(c); tmp = c->y; c->y = c->a; c->a = tmp; break;
	case 0x62: h6280_add_cycles(c, 2); h6280_clear_t(c); c->a = 0; break;
	case 0x82: h6280_add_cycles(c, 2); h6280_clear_t(c); c->x = 0; break;
	case 0xa2: h6280_add_cycles(c, 2); h6280_clear_t(c); c->x = fetch8(c); h6280_set_nz(c, c->x); break;
	case 0xc2: h6280_add_cycles(c, 2); h6280_clear_t(c); c->y = 0; break;
	case 0xe2: h6280_add_cycles(c, 2); h6280_clear_t(c); break;

	case 0x12: h6280_add_cycles(c, 7); h6280_op_ora(c, h6280_r8(c, ea_zpi(c))); break;
	case 0x32: h6280_add_cycles(c, 7); h6280_op_and(c, h6280_r8(c, ea_zpi(c))); break;
	case 0x52: h6280_add_cycles(c, 7); h6280_op_eor(c, h6280_r8(c, ea_zpi(c))); break;
	case 0x72: h6280_add_cycles(c, 7); h6280_op_adc(c, h6280_r8(c, ea_zpi(c))); break;
	case 0x92: h6280_add_cycles(c, 7); h6280_clear_t(c); h6280_w8(c, ea_zpi(c), c->a); break;
	case 0xb2: h6280_add_cycles(c, 7); h6280_clear_t(c); c->a = h6280_r8(c, ea_zpi(c)); h6280_set_nz(c, c->a); break;
	case 0xd2: h6280_add_cycles(c, 7); h6280_op_cmp(c, c->a, h6280_r8(c, ea_zpi(c))); break;
	case 0xf2: h6280_add_cycles(c, 7); h6280_op_sbc(c, h6280_r8(c, ea_zpi(c))); break;

	/* x3 */
	case 0x03: case 0x13: case 0x23: h6280_add_cycles(c, 5); h6280_clear_t(c); (void)fetch8(c); break;
	case 0x33: h6280_add_cycles(c, 2); h6280_clear_t(c); break;
	case 0x43: h6280_add_cycles(c, 4); h6280_clear_t(c); h6280_op_tma(c, fetch8(c)); break;
	case 0x53: h6280_add_cycles(c, 5); h6280_clear_t(c); h6280_op_tam(c, fetch8(c)); break;
	case 0x63: h6280_add_cycles(c, 4); h6280_clear_t(c); break;
	case 0x73: exec_block_xfer(c, 0); break;
	case 0x83: h6280_add_cycles(c, 7); imm = fetch8(c); h6280_op_tst(c, imm, h6280_r8z(c, ea_zpg(c))); break;
	case 0x93: h6280_add_cycles(c, 8); imm = fetch8(c); h6280_op_tst(c, imm, h6280_r8(c, ea_abs(c))); break;
	case 0xa3: h6280_add_cycles(c, 7); imm = fetch8(c); h6280_op_tst(c, imm, h6280_r8z(c, ea_zpx(c))); break;
	case 0xb3: h6280_add_cycles(c, 8); imm = fetch8(c); h6280_op_tst(c, imm, h6280_r8(c, ea_abx(c))); break;
	case 0xc3: exec_block_xfer(c, 1); break;
	case 0xd3: exec_block_xfer(c, 2); break;
	case 0xe3: exec_block_xfer(c, 3); break;
	case 0xf3: exec_block_xfer(c, 4); break;

	/* x4 */
	case 0x04: h6280_add_cycles(c, 6); ea = ea_zpg(c); h6280_w8z(c, ea, h6280_op_tsb(c, h6280_r8z(c, ea))); break;
	case 0x24: h6280_add_cycles(c, 4); h6280_op_bit(c, h6280_r8z(c, ea_zpg(c))); break;
	case 0x44:
		h6280_push8(c, (uint8_t)(c->pc >> 8)); h6280_push8(c, (uint8_t)c->pc);
		h6280_add_cycles(c, 4); do_bra(c, 1);
		break;
	case 0x64: h6280_add_cycles(c, 4); h6280_clear_t(c); h6280_w8z(c, ea_zpg(c), 0); break;
	case 0x84: h6280_add_cycles(c, 4); h6280_clear_t(c); h6280_w8z(c, ea_zpg(c), c->y); break;
	case 0xa4: h6280_add_cycles(c, 4); h6280_clear_t(c); c->y = h6280_r8z(c, ea_zpg(c)); h6280_set_nz(c, c->y); break;
	case 0xc4: h6280_add_cycles(c, 4); h6280_op_cmp(c, c->y, h6280_r8z(c, ea_zpg(c))); break;
	case 0xe4: h6280_add_cycles(c, 4); h6280_op_cmp(c, c->x, h6280_r8z(c, ea_zpg(c))); break;

	case 0x14: h6280_add_cycles(c, 6); ea = ea_zpg(c); h6280_w8z(c, ea, h6280_op_trb(c, h6280_r8z(c, ea))); break;
	case 0x34: h6280_add_cycles(c, 4); h6280_op_bit(c, h6280_r8z(c, ea_zpx(c))); break;
	case 0x54: h6280_add_cycles(c, 3); c->clocks_per_cycle = 4; break;
	case 0x74: h6280_add_cycles(c, 4); h6280_clear_t(c); h6280_w8z(c, ea_zpx(c), 0); break;
	case 0x94: h6280_add_cycles(c, 4); h6280_clear_t(c); h6280_w8z(c, ea_zpx(c), c->y); break;
	case 0xb4: h6280_add_cycles(c, 4); h6280_clear_t(c); c->y = h6280_r8z(c, ea_zpx(c)); h6280_set_nz(c, c->y); break;
	case 0xd4: h6280_add_cycles(c, 3); c->clocks_per_cycle = 1; break;
	case 0xf4: h6280_add_cycles(c, 2); c->p |= H6280_F_T; break;

	/* x5 */
	case 0x05: h6280_add_cycles(c, 4); h6280_op_ora(c, h6280_r8z(c, ea_zpg(c))); break;
	case 0x25: h6280_add_cycles(c, 4); h6280_op_and(c, h6280_r8z(c, ea_zpg(c))); break;
	case 0x45: h6280_add_cycles(c, 4); h6280_op_eor(c, h6280_r8z(c, ea_zpg(c))); break;
	case 0x65: h6280_add_cycles(c, 4); h6280_op_adc(c, h6280_r8z(c, ea_zpg(c))); break;
	case 0x85: h6280_add_cycles(c, 4); h6280_clear_t(c); h6280_w8z(c, ea_zpg(c), c->a); break;
	case 0xa5: h6280_add_cycles(c, 4); h6280_clear_t(c); c->a = h6280_r8z(c, ea_zpg(c)); h6280_set_nz(c, c->a); break;
	case 0xc5: h6280_add_cycles(c, 4); h6280_op_cmp(c, c->a, h6280_r8z(c, ea_zpg(c))); break;
	case 0xe5: h6280_add_cycles(c, 4); h6280_op_sbc(c, h6280_r8z(c, ea_zpg(c))); break;

	case 0x15: h6280_add_cycles(c, 4); h6280_op_ora(c, h6280_r8z(c, ea_zpx(c))); break;
	case 0x35: h6280_add_cycles(c, 4); h6280_op_and(c, h6280_r8z(c, ea_zpx(c))); break;
	case 0x55: h6280_add_cycles(c, 4); h6280_op_eor(c, h6280_r8z(c, ea_zpx(c))); break;
	case 0x75: h6280_add_cycles(c, 4); h6280_op_adc(c, h6280_r8z(c, ea_zpx(c))); break;
	case 0x95: h6280_add_cycles(c, 4); h6280_clear_t(c); h6280_w8z(c, ea_zpx(c), c->a); break;
	case 0xb5: h6280_add_cycles(c, 4); h6280_clear_t(c); c->a = h6280_r8z(c, ea_zpx(c)); h6280_set_nz(c, c->a); break;
	case 0xd5: h6280_add_cycles(c, 4); h6280_op_cmp(c, c->a, h6280_r8z(c, ea_zpx(c))); break;
	case 0xf5: h6280_add_cycles(c, 4); h6280_op_sbc(c, h6280_r8z(c, ea_zpx(c))); break;

	/* x6 */
	case 0x06: h6280_add_cycles(c, 6); ea = ea_zpg(c); h6280_w8z(c, ea, h6280_op_asl(c, h6280_r8z(c, ea))); break;
	case 0x26: h6280_add_cycles(c, 6); ea = ea_zpg(c); h6280_w8z(c, ea, h6280_op_rol(c, h6280_r8z(c, ea))); break;
	case 0x46: h6280_add_cycles(c, 6); ea = ea_zpg(c); h6280_w8z(c, ea, h6280_op_lsr(c, h6280_r8z(c, ea))); break;
	case 0x66: h6280_add_cycles(c, 6); ea = ea_zpg(c); h6280_w8z(c, ea, h6280_op_ror(c, h6280_r8z(c, ea))); break;
	case 0x86: h6280_add_cycles(c, 4); h6280_clear_t(c); h6280_w8z(c, ea_zpg(c), c->x); break;
	case 0xa6: h6280_add_cycles(c, 4); h6280_clear_t(c); c->x = h6280_r8z(c, ea_zpg(c)); h6280_set_nz(c, c->x); break;
	case 0xc6: h6280_add_cycles(c, 6); ea = ea_zpg(c); h6280_w8z(c, ea, h6280_op_dec(c, h6280_r8z(c, ea))); break;
	case 0xe6: h6280_add_cycles(c, 6); ea = ea_zpg(c); h6280_w8z(c, ea, h6280_op_inc(c, h6280_r8z(c, ea))); break;

	case 0x16: h6280_add_cycles(c, 6); ea = ea_zpx(c); h6280_w8z(c, ea, h6280_op_asl(c, h6280_r8z(c, ea))); break;
	case 0x36: h6280_add_cycles(c, 6); ea = ea_zpx(c); h6280_w8z(c, ea, h6280_op_rol(c, h6280_r8z(c, ea))); break;
	case 0x56: h6280_add_cycles(c, 6); ea = ea_zpx(c); h6280_w8z(c, ea, h6280_op_lsr(c, h6280_r8z(c, ea))); break;
	case 0x76: h6280_add_cycles(c, 6); ea = ea_zpx(c); h6280_w8z(c, ea, h6280_op_ror(c, h6280_r8z(c, ea))); break;
	case 0x96: h6280_add_cycles(c, 4); h6280_clear_t(c); h6280_w8z(c, ea_zpy(c), c->x); break;
	case 0xb6: h6280_add_cycles(c, 4); h6280_clear_t(c); c->x = h6280_r8z(c, ea_zpy(c)); h6280_set_nz(c, c->x); break;
	case 0xd6: h6280_add_cycles(c, 6); ea = ea_zpx(c); h6280_w8z(c, ea, h6280_op_dec(c, h6280_r8z(c, ea))); break;
	case 0xf6: h6280_add_cycles(c, 6); ea = ea_zpx(c); h6280_w8z(c, ea, h6280_op_inc(c, h6280_r8z(c, ea))); break;

	/* x7: RMB0-7 / SMB0-7 */
	case 0x07: case 0x17: case 0x27: case 0x37: case 0x47: case 0x57: case 0x67: case 0x77:
		h6280_add_cycles(c, 7); h6280_clear_t(c); ea = ea_zpg(c);
		h6280_w8z(c, ea, (uint8_t)(h6280_r8z(c, ea) & ~(1u << (op >> 4))));
		break;
	case 0x87: case 0x97: case 0xa7: case 0xb7: case 0xc7: case 0xd7: case 0xe7: case 0xf7:
		h6280_add_cycles(c, 7); h6280_clear_t(c); ea = ea_zpg(c);
		h6280_w8z(c, ea, (uint8_t)(h6280_r8z(c, ea) | (1u << ((op >> 4) & 7u))));
		break;

	/* x8 */
	case 0x08: h6280_add_cycles(c, 3); h6280_clear_t(c); h6280_push8(c, c->p); break;
	case 0x28: h6280_add_cycles(c, 4); c->p = (uint8_t)(h6280_pull8(c) | H6280_F_B); h6280_check_irq_lines(c); break;
	case 0x48: h6280_add_cycles(c, 3); h6280_clear_t(c); h6280_push8(c, c->a); break;
	case 0x68: h6280_add_cycles(c, 4); h6280_clear_t(c); c->a = h6280_pull8(c); h6280_set_nz(c, c->a); break;
	case 0x88: h6280_add_cycles(c, 2); h6280_clear_t(c); c->y--; h6280_set_nz(c, c->y); break;
	case 0xa8: h6280_add_cycles(c, 2); h6280_clear_t(c); c->y = c->a; h6280_set_nz(c, c->y); break;
	case 0xc8: h6280_add_cycles(c, 2); h6280_clear_t(c); c->y++; h6280_set_nz(c, c->y); break;
	case 0xe8: h6280_add_cycles(c, 2); h6280_clear_t(c); c->x++; h6280_set_nz(c, c->x); break;

	case 0x18: h6280_add_cycles(c, 2); h6280_clear_t(c); c->p &= (uint8_t)~H6280_F_C; break;
	case 0x38: h6280_add_cycles(c, 2); h6280_clear_t(c); c->p |= H6280_F_C; break;
	case 0x58: h6280_add_cycles(c, 2); h6280_clear_t(c); if (c->p & H6280_F_I) { c->p &= (uint8_t)~H6280_F_I; h6280_check_irq_lines(c); } break;
	case 0x78: h6280_add_cycles(c, 2); h6280_clear_t(c); c->p |= H6280_F_I; break;
	case 0x98: h6280_add_cycles(c, 2); h6280_clear_t(c); c->a = c->y; h6280_set_nz(c, c->a); break;
	case 0xb8: h6280_add_cycles(c, 2); h6280_clear_t(c); c->p &= (uint8_t)~H6280_F_V; break;
	case 0xd8: h6280_add_cycles(c, 2); h6280_clear_t(c); c->p &= (uint8_t)~H6280_F_D; break;
	case 0xf8: h6280_add_cycles(c, 2); h6280_clear_t(c); c->p |= H6280_F_D; break;

	/* x9 */
	case 0x09: h6280_add_cycles(c, 2); h6280_op_ora(c, fetch8(c)); break;
	case 0x29: h6280_add_cycles(c, 2); h6280_op_and(c, fetch8(c)); break;
	case 0x49: h6280_add_cycles(c, 2); h6280_op_eor(c, fetch8(c)); break;
	case 0x69: h6280_add_cycles(c, 2); h6280_op_adc(c, fetch8(c)); break;
	case 0x89: h6280_add_cycles(c, 2); h6280_op_bit(c, fetch8(c)); break;
	case 0xa9: h6280_add_cycles(c, 2); h6280_clear_t(c); c->a = fetch8(c); h6280_set_nz(c, c->a); break;
	case 0xc9: h6280_add_cycles(c, 2); h6280_op_cmp(c, c->a, fetch8(c)); break;
	case 0xe9: h6280_add_cycles(c, 2); h6280_op_sbc(c, fetch8(c)); break;

	case 0x19: h6280_add_cycles(c, 5); h6280_op_ora(c, h6280_r8(c, ea_aby(c))); break;
	case 0x39: h6280_add_cycles(c, 5); h6280_op_and(c, h6280_r8(c, ea_aby(c))); break;
	case 0x59: h6280_add_cycles(c, 5); h6280_op_eor(c, h6280_r8(c, ea_aby(c))); break;
	case 0x79: h6280_add_cycles(c, 5); h6280_op_adc(c, h6280_r8(c, ea_aby(c))); break;
	case 0x99: h6280_add_cycles(c, 5); h6280_clear_t(c); h6280_w8(c, ea_aby(c), c->a); break;
	case 0xb9: h6280_add_cycles(c, 5); h6280_clear_t(c); c->a = h6280_r8(c, ea_aby(c)); h6280_set_nz(c, c->a); break;
	case 0xd9: h6280_add_cycles(c, 5); h6280_op_cmp(c, c->a, h6280_r8(c, ea_aby(c))); break;
	case 0xf9: h6280_add_cycles(c, 5); h6280_op_sbc(c, h6280_r8(c, ea_aby(c))); break;

	/* xA */
	case 0x0a: h6280_add_cycles(c, 2); c->a = h6280_op_asl(c, c->a); break;
	case 0x2a: h6280_add_cycles(c, 2); c->a = h6280_op_rol(c, c->a); break;
	case 0x4a: h6280_add_cycles(c, 2); c->a = h6280_op_lsr(c, c->a); break;
	case 0x6a: h6280_add_cycles(c, 2); c->a = h6280_op_ror(c, c->a); break;
	case 0x8a: h6280_add_cycles(c, 2); h6280_clear_t(c); c->a = c->x; h6280_set_nz(c, c->a); break;
	case 0xaa: h6280_add_cycles(c, 2); h6280_clear_t(c); c->x = c->a; h6280_set_nz(c, c->x); break;
	case 0xca: h6280_add_cycles(c, 2); h6280_clear_t(c); c->x--; h6280_set_nz(c, c->x); break;
	case 0xea: h6280_add_cycles(c, 2); h6280_clear_t(c); break;

	case 0x1a: h6280_add_cycles(c, 2); c->a = h6280_op_inc(c, c->a); break;
	case 0x3a: h6280_add_cycles(c, 2); c->a = h6280_op_dec(c, c->a); break;
	case 0x5a: h6280_add_cycles(c, 3); h6280_clear_t(c); h6280_push8(c, c->y); break;
	case 0x7a: h6280_add_cycles(c, 4); h6280_clear_t(c); c->y = h6280_pull8(c); h6280_set_nz(c, c->y); break;
	case 0x9a: h6280_add_cycles(c, 2); h6280_clear_t(c); c->sp = c->x; break;
	case 0xba: h6280_add_cycles(c, 2); h6280_clear_t(c); c->x = c->sp; h6280_set_nz(c, c->x); break;
	case 0xda: h6280_add_cycles(c, 3); h6280_clear_t(c); h6280_push8(c, c->x); break;
	case 0xfa: h6280_add_cycles(c, 4); h6280_clear_t(c); c->x = h6280_pull8(c); h6280_set_nz(c, c->x); break;

	/* xB */
	case 0x0b: case 0x1b: case 0x2b: case 0x3b: case 0x4b: case 0x5b: case 0x6b: case 0x7b:
	case 0x8b: case 0x9b: case 0xab: case 0xbb: case 0xcb: case 0xdb: case 0xeb: case 0xfb:
		h6280_add_cycles(c, 2); h6280_clear_t(c); break;

	/* xC */
	case 0x0c: h6280_add_cycles(c, 7); ea = ea_abs(c); h6280_w8(c, ea, h6280_op_tsb(c, h6280_r8(c, ea))); break;
	case 0x2c: h6280_add_cycles(c, 5); h6280_op_bit(c, h6280_r8(c, ea_abs(c))); break;
	case 0x4c: h6280_add_cycles(c, 4); ea = ea_abs(c); h6280_clear_t(c); c->pc = ea; break;
	case 0x6c: h6280_add_cycles(c, 7); ea = ea_ind(c); h6280_clear_t(c); c->pc = ea; break;
	case 0x8c: h6280_add_cycles(c, 5); h6280_clear_t(c); h6280_w8(c, ea_abs(c), c->y); break;
	case 0xac: h6280_add_cycles(c, 5); h6280_clear_t(c); c->y = h6280_r8(c, ea_abs(c)); h6280_set_nz(c, c->y); break;
	case 0xcc: h6280_add_cycles(c, 5); h6280_op_cmp(c, c->y, h6280_r8(c, ea_abs(c))); break;
	case 0xec: h6280_add_cycles(c, 5); h6280_op_cmp(c, c->x, h6280_r8(c, ea_abs(c))); break;

	case 0x1c: h6280_add_cycles(c, 7); ea = ea_abs(c); h6280_w8(c, ea, h6280_op_trb(c, h6280_r8(c, ea))); break;
	case 0x3c: h6280_add_cycles(c, 5); h6280_op_bit(c, h6280_r8(c, ea_abx(c))); break;
	case 0x5c: case 0xdc: case 0xfc: h6280_add_cycles(c, 2); h6280_clear_t(c); break;
	case 0x7c: h6280_add_cycles(c, 7); ea = ea_iax(c); h6280_clear_t(c); c->pc = ea; break;
	case 0x9c: h6280_add_cycles(c, 5); h6280_clear_t(c); h6280_w8(c, ea_abs(c), 0); break;
	case 0xbc: h6280_add_cycles(c, 5); h6280_clear_t(c); c->y = h6280_r8(c, ea_abx(c)); h6280_set_nz(c, c->y); break;

	/* xD */
	case 0x0d: h6280_add_cycles(c, 5); h6280_op_ora(c, h6280_r8(c, ea_abs(c))); break;
	case 0x2d: h6280_add_cycles(c, 5); h6280_op_and(c, h6280_r8(c, ea_abs(c))); break;
	case 0x4d: h6280_add_cycles(c, 5); h6280_op_eor(c, h6280_r8(c, ea_abs(c))); break;
	case 0x6d: h6280_add_cycles(c, 5); h6280_op_adc(c, h6280_r8(c, ea_abs(c))); break;
	case 0x8d: h6280_add_cycles(c, 5); h6280_clear_t(c); h6280_w8(c, ea_abs(c), c->a); break;
	case 0xad: h6280_add_cycles(c, 5); h6280_clear_t(c); c->a = h6280_r8(c, ea_abs(c)); h6280_set_nz(c, c->a); break;
	case 0xcd: h6280_add_cycles(c, 5); h6280_op_cmp(c, c->a, h6280_r8(c, ea_abs(c))); break;
	case 0xed: h6280_add_cycles(c, 5); h6280_op_sbc(c, h6280_r8(c, ea_abs(c))); break;

	case 0x1d: h6280_add_cycles(c, 5); h6280_op_ora(c, h6280_r8(c, ea_abx(c))); break;
	case 0x3d: h6280_add_cycles(c, 5); h6280_op_and(c, h6280_r8(c, ea_abx(c))); break;
	case 0x5d: h6280_add_cycles(c, 5); h6280_op_eor(c, h6280_r8(c, ea_abx(c))); break;
	case 0x7d: h6280_add_cycles(c, 5); h6280_op_adc(c, h6280_r8(c, ea_abx(c))); break;
	case 0x9d: h6280_add_cycles(c, 5); h6280_clear_t(c); h6280_w8(c, ea_abx(c), c->a); break;
	case 0xbd: h6280_add_cycles(c, 5); h6280_clear_t(c); c->a = h6280_r8(c, ea_abx(c)); h6280_set_nz(c, c->a); break;
	case 0xdd: h6280_add_cycles(c, 5); h6280_op_cmp(c, c->a, h6280_r8(c, ea_abx(c))); break;
	case 0xfd: h6280_add_cycles(c, 5); h6280_op_sbc(c, h6280_r8(c, ea_abx(c))); break;

	/* xE */
	case 0x0e: h6280_add_cycles(c, 7); ea = ea_abs(c); h6280_w8(c, ea, h6280_op_asl(c, h6280_r8(c, ea))); break;
	case 0x2e: h6280_add_cycles(c, 7); ea = ea_abs(c); h6280_w8(c, ea, h6280_op_rol(c, h6280_r8(c, ea))); break;
	case 0x4e: h6280_add_cycles(c, 7); ea = ea_abs(c); h6280_w8(c, ea, h6280_op_lsr(c, h6280_r8(c, ea))); break;
	case 0x6e: h6280_add_cycles(c, 7); ea = ea_abs(c); h6280_w8(c, ea, h6280_op_ror(c, h6280_r8(c, ea))); break;
	case 0x8e: h6280_add_cycles(c, 5); h6280_clear_t(c); h6280_w8(c, ea_abs(c), c->x); break;
	case 0xae: h6280_add_cycles(c, 5); h6280_clear_t(c); c->x = h6280_r8(c, ea_abs(c)); h6280_set_nz(c, c->x); break;
	case 0xce: h6280_add_cycles(c, 7); ea = ea_abs(c); h6280_w8(c, ea, h6280_op_dec(c, h6280_r8(c, ea))); break;
	case 0xee: h6280_add_cycles(c, 7); ea = ea_abs(c); h6280_w8(c, ea, h6280_op_inc(c, h6280_r8(c, ea))); break;

	case 0x1e: h6280_add_cycles(c, 7); ea = ea_abx(c); h6280_w8(c, ea, h6280_op_asl(c, h6280_r8(c, ea))); break;
	case 0x3e: h6280_add_cycles(c, 7); ea = ea_abx(c); h6280_w8(c, ea, h6280_op_rol(c, h6280_r8(c, ea))); break;
	case 0x5e: h6280_add_cycles(c, 7); ea = ea_abx(c); h6280_w8(c, ea, h6280_op_lsr(c, h6280_r8(c, ea))); break;
	case 0x7e: h6280_add_cycles(c, 7); ea = ea_abx(c); h6280_w8(c, ea, h6280_op_ror(c, h6280_r8(c, ea))); break;
	case 0x9e: h6280_add_cycles(c, 5); h6280_clear_t(c); h6280_w8(c, ea_abx(c), 0); break;
	case 0xbe: h6280_add_cycles(c, 5); h6280_clear_t(c); c->x = h6280_r8(c, ea_aby(c)); h6280_set_nz(c, c->x); break;
	case 0xde: h6280_add_cycles(c, 7); ea = ea_abx(c); h6280_w8(c, ea, h6280_op_dec(c, h6280_r8(c, ea))); break;
	case 0xfe: h6280_add_cycles(c, 7); ea = ea_abx(c); h6280_w8(c, ea, h6280_op_inc(c, h6280_r8(c, ea))); break;

	/* xF: BBR0-7 / BBS0-7 */
	case 0x0f: case 0x1f: case 0x2f: case 0x3f: case 0x4f: case 0x5f: case 0x6f: case 0x7f:
		h6280_add_cycles(c, 4); tmp = h6280_r8z(c, ea_zpg(c));
		do_bra(c, !(tmp & (1u << (op >> 4))));
		break;
	case 0x8f: case 0x9f: case 0xaf: case 0xbf: case 0xcf: case 0xdf: case 0xef: case 0xff:
		h6280_add_cycles(c, 4); tmp = h6280_r8z(c, ea_zpg(c));
		do_bra(c, (tmp & (1u << ((op >> 4) & 7u))) != 0);
		break;
	}
}

int gb_h6280_run(gb_h6280 *c, int cycles)
{
	if (cycles <= 0)
		return 0;

	const uint64_t start = c->total_cycles;
	c->icount = cycles;

	if (c->irq_pending == 2)
		c->irq_pending--;

	do
	{
		c->ppc = c->pc;
		const uint8_t op = fetch8(c);
		exec_op(c, op);
		(void)h6280_step_end(c, c->pc);
	} while (c->icount > 0);

	return (int)(c->total_cycles - start);
}
