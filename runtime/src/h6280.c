/*
    Name:        h6280.c
    Description: Hudson Soft HuC6280 CPU core in C11 (all 256 opcodes, MPR0-7, timer, IRQ1/IRQ2/TIMER/NMI,
                 T-flag ALU operations, BCD ADC/SBC, block transfers TII/TDD/TIN/TIA/TAI, CSH/CSL)
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
    After MAME 0.289's src/devices/cpu/h6280/h6280.cpp (BSD-3-Clause, Bryan McPhail).
*/
#include "gunball/h6280.h"

#include <string.h>

enum {
	F_C = 0x01,
	F_Z = 0x02,
	F_I = 0x04,
	F_D = 0x08,
	F_B = 0x10,
	F_T = 0x20,
	F_V = 0x40,
	F_N = 0x80
};

enum {
	VEC_IRQ2  = 0xfff6,
	VEC_IRQ1  = 0xfff8,
	VEC_TIMER = 0xfffa,
	VEC_NMI   = 0xfffc,
	VEC_RESET = 0xfffe
};

static inline void add_cycles(gb_h6280 *c, int cyc)
{
	const int clks = cyc * (int)c->clocks_per_cycle;
	c->icount -= clks;
	c->timer_value -= clks;
	c->total_cycles += (uint64_t)clks;
}

static inline uint32_t translate(const gb_h6280 *c, uint16_t addr)
{
	return ((uint32_t)c->mmr[(addr >> 13) & 7u] << 13) | (uint32_t)(addr & 0x1fffu);
}

static inline void check_irq_lines(gb_h6280 *c)
{
	if (!c->irq_pending)
		c->irq_pending = 2;
}

/* --- Internal I/O (h6280.cpp: internal_map 0x1FE800-0x1FF7FF) ------------------------------------------------ */

static uint8_t bus_read21(gb_h6280 *c, uint32_t addr21)
{
	addr21 &= 0x1fffffu;
	if (addr21 >= 0x1fe800u && addr21 <= 0x1ff7ffu)
	{
		if (addr21 < 0x1fec00u)
			return c->io_buffer; /* PSG read -> io_buffer */
		if (addr21 < 0x1ff000u)
			return (uint8_t)(((c->timer_value >> 10) & 0x7f) | (c->io_buffer & 0x80u)); /* timer_r */
		if (addr21 < 0x1ff400u)
			return c->io_buffer; /* port_r (unconnected on Gun Ball) */
		/* irq_status_r (0x1FF400-0x1FF7FF): ~H6280_IRQ_MASK = ~7 = 0xF8 */
		switch (addr21 & 3u)
		{
		case 2:
			return (uint8_t)(c->irq_mask | (c->io_buffer & 0xf8u));
		case 3:
		{
			uint8_t st = 0;
			if (c->irq_state[GB_H6280_IRQ2])  st |= 1u;
			if (c->irq_state[GB_H6280_IRQ1])  st |= 2u;
			if (c->irq_state[GB_H6280_TIMER]) st |= 4u;
			return (uint8_t)(st | (c->io_buffer & 0xf8u));
		}
		default:
			return c->io_buffer;
		}
	}
	return c->read8(c->ctx, addr21);
}

static void bus_write21(gb_h6280 *c, uint32_t addr21, uint8_t data)
{
	addr21 &= 0x1fffffu;
	if (addr21 >= 0x1fe800u && addr21 <= 0x1ff7ffu)
	{
		c->io_buffer = data;
		if (addr21 < 0x1fec00u)
			return; /* PSG unused on Gun Ball */
		if (addr21 < 0x1ff000u)
		{
			if ((addr21 & 1u) == 0u)
			{
				c->timer_load = ((int32_t)(data & 0x7fu) + 1) * 1024;
			}
			else
			{
				if ((data & 1u) && c->timer_status == 0)
					c->timer_value = c->timer_load;
				c->timer_status = data & 1u;
			}
			return;
		}
		if (addr21 < 0x1ff400u)
			return; /* port_w (unconnected on Gun Ball) */
		switch (addr21 & 3u)
		{
		case 2:
			c->irq_mask = data & 7u;
			check_irq_lines(c);
			break;
		case 3:
			gb_h6280_set_irq(c, GB_H6280_TIMER, 0);
			break;
		default:
			break;
		}
		return;
	}
	c->write8(c->ctx, addr21, data);
}

/* --- CPU memory helpers (h6280.cpp lines 2314-2403) ---------------------------------------------------------- */

static inline void check_vdc_vce_penalty(gb_h6280 *c, uint16_t addr)
{
	if ((translate(c, addr) & 0x1ff800u) == 0x1fe000u)
		add_cycles(c, 1);
}

static inline uint8_t prog_r8(gb_h6280 *c, uint16_t addr)
{
	check_vdc_vce_penalty(c, addr);
	return bus_read21(c, translate(c, addr));
}

static inline void prog_w8(gb_h6280 *c, uint16_t addr, uint8_t data)
{
	check_vdc_vce_penalty(c, addr);
	bus_write21(c, translate(c, addr), data);
}

static inline uint8_t prog_r8z(gb_h6280 *c, uint16_t addr)
{
	return bus_read21(c, ((uint32_t)c->mmr[1] << 13) | (addr & 0x1fffu));
}

static inline void prog_w8z(gb_h6280 *c, uint16_t addr, uint8_t data)
{
	bus_write21(c, ((uint32_t)c->mmr[1] << 13) | (addr & 0x1fffu), data);
}

static inline uint16_t prog_r16(gb_h6280 *c, uint16_t addr)
{
	const uint8_t lo = bus_read21(c, translate(c, addr));
	const uint8_t hi = bus_read21(c, translate(c, (uint16_t)(addr + 1u)));
	return (uint16_t)(lo | ((uint16_t)hi << 8));
}

static inline uint16_t prog_r16z(gb_h6280 *c, uint16_t addr)
{
	const uint32_t base = (uint32_t)c->mmr[1] << 13;
	const uint8_t lo = bus_read21(c, base | (addr & 0x1fffu));
	const uint16_t next = ((addr & 0xffu) == 0xffu) ? (uint16_t)(addr - 0xffu) : (uint16_t)(addr + 1u);
	const uint8_t hi = bus_read21(c, base | (next & 0x1fffu));
	return (uint16_t)(lo | ((uint16_t)hi << 8));
}

static inline uint8_t fetch8(gb_h6280 *c)
{
	const uint8_t v = bus_read21(c, translate(c, c->pc));
	c->pc++;
	return v;
}

static inline void push8(gb_h6280 *c, uint8_t v)
{
	bus_write21(c, ((uint32_t)c->mmr[1] << 13) | 0x100u | c->sp, v);
	c->sp--;
}

static inline uint8_t pull8(gb_h6280 *c)
{
	c->sp++;
	return bus_read21(c, ((uint32_t)c->mmr[1] << 13) | 0x100u | c->sp);
}

/* --- Addressing modes ---------------------------------------------------------------------------------------- */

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
static inline uint16_t ea_zpi(gb_h6280 *c) { return prog_r16z(c, (uint16_t)fetch8(c)); }
static inline uint16_t ea_idx(gb_h6280 *c) { return prog_r16z(c, (uint16_t)(uint8_t)(fetch8(c) + c->x)); }
static inline uint16_t ea_idy(gb_h6280 *c) { return (uint16_t)(prog_r16z(c, (uint16_t)fetch8(c)) + c->y); }

static inline uint16_t ea_ind(gb_h6280 *c)
{
	const uint16_t ptr = ea_abs(c);
	const uint8_t lo = prog_r8(c, ptr);
	const uint8_t hi = prog_r8(c, (uint16_t)(ptr + 1u));
	return (uint16_t)(lo | ((uint16_t)hi << 8));
}

static inline uint16_t ea_iax(gb_h6280 *c)
{
	const uint16_t ptr = (uint16_t)(ea_abs(c) + c->x);
	const uint8_t lo = prog_r8(c, ptr);
	const uint8_t hi = prog_r8(c, (uint16_t)(ptr + 1u));
	return (uint16_t)(lo | ((uint16_t)hi << 8));
}

/* --- Flags and ALU operations -------------------------------------------------------------------------------- */

static inline void set_nz(gb_h6280 *c, uint8_t v)
{
	c->p = (uint8_t)((c->p & ~(F_N | F_T | F_Z)) | (v & F_N) | (v == 0 ? F_Z : 0));
}

static inline void clear_t(gb_h6280 *c)
{
	c->p &= (uint8_t)~F_T;
}

static inline void do_bra(gb_h6280 *c, int cond)
{
	clear_t(c);
	if (cond)
	{
		add_cycles(c, 4);
		const int8_t rel = (int8_t)fetch8(c);
		c->pc = (uint16_t)(c->pc + rel);
	}
	else
	{
		c->pc++;
		add_cycles(c, 2);
	}
}

static uint8_t adc_core(gb_h6280 *c, uint8_t lhs, uint8_t rhs)
{
	if (c->p & F_D)
	{
		const int cy = c->p & F_C;
		int lo = (lhs & 0x0f) + (rhs & 0x0f) + cy;
		int hi = (lhs & 0xf0) + (rhs & 0xf0);
		c->p &= (uint8_t)~F_C;
		if (lo > 0x09) { hi += 0x10; lo += 0x06; }
		if (hi > 0x90) { hi += 0x60; }
		if (hi & 0xff00) c->p |= F_C;
		add_cycles(c, 1);
		return (uint8_t)((lo & 0x0f) + (hi & 0xf0));
	}
	const int cy = c->p & F_C;
	const int sum = (int)lhs + (int)rhs + cy;
	c->p &= (uint8_t)~(F_V | F_C);
	if ((~(lhs ^ rhs) & (lhs ^ sum)) & F_N) c->p |= F_V;
	if (sum & 0xff00) c->p |= F_C;
	return (uint8_t)sum;
}

static void op_adc(gb_h6280 *c, uint8_t rhs)
{
	if (c->p & F_T)
	{
		clear_t(c);
		const uint16_t ea = c->x;
		const uint8_t res = adc_core(c, prog_r8z(c, ea), rhs);
		set_nz(c, res);
		prog_w8z(c, ea, res);
		add_cycles(c, 3);
	}
	else
	{
		c->a = adc_core(c, c->a, rhs);
		set_nz(c, c->a);
	}
}

static uint8_t sbc_core(gb_h6280 *c, uint8_t lhs, uint8_t rhs)
{
	const int borrow = (c->p & F_C) ^ F_C;
	const int sum = (int)lhs - (int)rhs - borrow;
	if (c->p & F_D)
	{
		int lo = (lhs & 0x0f) - (rhs & 0x0f) - borrow;
		int hi = (lhs & 0xf0) - (rhs & 0xf0);
		c->p &= (uint8_t)~F_C;
		if (lo & 0xf0) lo -= 6;
		if (lo & 0x80) hi -= 0x10;
		if (hi & 0x0f00) hi -= 0x60;
		if ((sum & 0xff00) == 0) c->p |= F_C;
		add_cycles(c, 1);
		return (uint8_t)((lo & 0x0f) + (hi & 0xf0));
	}
	c->p &= (uint8_t)~(F_V | F_C);
	if (((lhs ^ rhs) & (lhs ^ sum)) & F_N) c->p |= F_V;
	if ((sum & 0xff00) == 0) c->p |= F_C;
	return (uint8_t)sum;
}

static void op_sbc(gb_h6280 *c, uint8_t rhs)
{
	if (c->p & F_T)
	{
		clear_t(c);
		const uint16_t ea = c->x;
		const uint8_t res = sbc_core(c, prog_r8z(c, ea), rhs);
		set_nz(c, res);
		prog_w8z(c, ea, res);
		add_cycles(c, 3);
	}
	else
	{
		c->a = sbc_core(c, c->a, rhs);
		set_nz(c, c->a);
	}
}

static void op_ora(gb_h6280 *c, uint8_t rhs)
{
	if (c->p & F_T)
	{
		clear_t(c);
		const uint16_t ea = c->x;
		const uint8_t res = (uint8_t)(prog_r8z(c, ea) | rhs);
		prog_w8z(c, ea, res);
		set_nz(c, res);
		add_cycles(c, 3);
	}
	else
	{
		c->a |= rhs;
		set_nz(c, c->a);
	}
}

static void op_and(gb_h6280 *c, uint8_t rhs)
{
	if (c->p & F_T)
	{
		clear_t(c);
		const uint16_t ea = c->x;
		const uint8_t res = (uint8_t)(prog_r8z(c, ea) & rhs);
		prog_w8z(c, ea, res);
		set_nz(c, res);
		add_cycles(c, 3);
	}
	else
	{
		c->a &= rhs;
		set_nz(c, c->a);
	}
}

static void op_eor(gb_h6280 *c, uint8_t rhs)
{
	if (c->p & F_T)
	{
		clear_t(c);
		const uint16_t ea = c->x;
		const uint8_t res = (uint8_t)(prog_r8z(c, ea) ^ rhs);
		prog_w8z(c, ea, res);
		set_nz(c, res);
		add_cycles(c, 3);
	}
	else
	{
		c->a ^= rhs;
		set_nz(c, c->a);
	}
}

static inline void op_cmp(gb_h6280 *c, uint8_t reg, uint8_t val)
{
	clear_t(c);
	c->p = (uint8_t)((c->p & ~F_C) | (reg >= val ? F_C : 0));
	set_nz(c, (uint8_t)(reg - val));
}

static inline void op_bit(gb_h6280 *c, uint8_t val)
{
	c->p = (uint8_t)((c->p & ~(F_N | F_V | F_T | F_Z))
		| (val & 0x80u ? F_N : 0)
		| (val & 0x40u ? F_V : 0)
		| ((val & c->a) ? 0 : F_Z));
}

static inline void op_tst(gb_h6280 *c, uint8_t imm, uint8_t val)
{
	c->p = (uint8_t)((c->p & ~(F_N | F_V | F_T | F_Z))
		| (val & 0x80u ? F_N : 0)
		| (val & 0x40u ? F_V : 0)
		| ((val & imm) ? 0 : F_Z));
}

static inline uint8_t op_tsb(gb_h6280 *c, uint8_t val)
{
	clear_t(c);
	c->p = (uint8_t)((c->p & ~(F_N | F_V | F_T | F_Z))
		| (val & 0x80u ? F_N : 0)
		| (val & 0x40u ? F_V : 0)
		| ((val | c->a) ? 0 : F_Z));
	return (uint8_t)(val | c->a);
}

static inline uint8_t op_trb(gb_h6280 *c, uint8_t val)
{
	clear_t(c);
	c->p = (uint8_t)((c->p & ~(F_N | F_V | F_T | F_Z))
		| (val & 0x80u ? F_N : 0)
		| (val & 0x40u ? F_V : 0)
		| ((val & (uint8_t)~c->a) ? 0 : F_Z));
	return (uint8_t)(val & (uint8_t)~c->a);
}

static inline uint8_t op_asl(gb_h6280 *c, uint8_t v)
{
	clear_t(c);
	c->p = (uint8_t)((c->p & ~F_C) | ((v >> 7) & F_C));
	v = (uint8_t)(v << 1);
	set_nz(c, v);
	return v;
}

static inline uint8_t op_lsr(gb_h6280 *c, uint8_t v)
{
	clear_t(c);
	c->p = (uint8_t)((c->p & ~F_C) | (v & F_C));
	v >>= 1;
	set_nz(c, v);
	return v;
}

static inline uint8_t op_rol(gb_h6280 *c, uint8_t v)
{
	clear_t(c);
	const int t = ((int)v << 1) | (c->p & F_C);
	c->p = (uint8_t)((c->p & ~F_C) | ((t >> 8) & F_C));
	v = (uint8_t)t;
	set_nz(c, v);
	return v;
}

static inline uint8_t op_ror(gb_h6280 *c, uint8_t v)
{
	clear_t(c);
	const int t = (int)v | ((c->p & F_C) << 8);
	c->p = (uint8_t)((c->p & ~F_C) | (v & F_C));
	v = (uint8_t)(t >> 1);
	set_nz(c, v);
	return v;
}

static inline uint8_t op_inc(gb_h6280 *c, uint8_t v) { clear_t(c); v++; set_nz(c, v); return v; }
static inline uint8_t op_dec(gb_h6280 *c, uint8_t v) { clear_t(c); v--; set_nz(c, v); return v; }

/* Block transfer instructions (h6280.cpp lines 1675-1803) */
static void op_block_xfer(gb_h6280 *c, int mode)
{
	clear_t(c);
	uint16_t from = prog_r16(c, c->pc);
	uint16_t to   = prog_r16(c, (uint16_t)(c->pc + 2u));
	uint32_t len  = prog_r16(c, (uint16_t)(c->pc + 4u));
	c->pc = (uint16_t)(c->pc + 6u);
	if (len == 0) len = 0x10000u;
	add_cycles(c, (int)(6u * len + 17u));

	int alt = 0;
	while (len--)
	{
		switch (mode)
		{
		case 0: /* TII */ prog_w8(c, to++, prog_r8(c, from++)); break;
		case 1: /* TDD */ prog_w8(c, to--, prog_r8(c, from--)); break;
		case 2: /* TIN */ prog_w8(c, to, prog_r8(c, from++)); break;
		case 3: /* TIA */ prog_w8(c, (uint16_t)(to + alt), prog_r8(c, from++)); alt ^= 1; break;
		case 4: /* TAI */ prog_w8(c, to++, prog_r8(c, (uint16_t)(from + alt))); alt ^= 1; break;
		}
	}
}

/* --- Interrupt dispatch -------------------------------------------------------------------------------------- */

static void do_interrupt(gb_h6280 *c, uint16_t vector)
{
	add_cycles(c, 7);
	push8(c, (uint8_t)(c->pc >> 8));
	push8(c, (uint8_t)(c->pc & 0xffu));
	c->p &= (uint8_t)~F_B;
	push8(c, c->p);
	c->p = (uint8_t)((c->p & ~F_D) | F_I);
	const uint8_t lo = prog_r8(c, vector);
	const uint8_t hi = prog_r8(c, (uint16_t)(vector + 1u));
	c->pc = (uint16_t)(lo | ((uint16_t)hi << 8));
}

static void check_and_take_irq(gb_h6280 *c)
{
	if (c->nmi_state)
	{
		c->nmi_state = 0;
		do_interrupt(c, VEC_NMI);
	}
	else if ((c->p & F_I) == 0)
	{
		if (c->irq_state[GB_H6280_TIMER] && !(c->irq_mask & 4u))
			do_interrupt(c, VEC_TIMER);
		else if (c->irq_state[GB_H6280_IRQ1] && !(c->irq_mask & 2u))
			do_interrupt(c, VEC_IRQ1);
		else if (c->irq_state[GB_H6280_IRQ2] && !(c->irq_mask & 1u))
			do_interrupt(c, VEC_IRQ2);
	}
}

/* --- Single opcode execution (all 256 opcodes, h6280.cpp lines 1927-2213) ------------------------------------ */

static void exec_op(gb_h6280 *c, uint8_t op)
{
	uint16_t ea;
	uint8_t imm, tmp;

	switch (op)
	{
	/* x0 */
	case 0x00: /* BRK */
		add_cycles(c, 8); clear_t(c); c->pc++;
		push8(c, (uint8_t)(c->pc >> 8)); push8(c, (uint8_t)c->pc); push8(c, c->p);
		c->p = (uint8_t)((c->p & ~F_D) | F_I);
		c->pc = (uint16_t)(prog_r8(c, VEC_IRQ2) | ((uint16_t)prog_r8(c, VEC_IRQ2 + 1) << 8));
		break;
	case 0x20: /* JSR ABS */
		add_cycles(c, 7); ea = ea_abs(c); clear_t(c); c->pc--;
		push8(c, (uint8_t)(c->pc >> 8)); push8(c, (uint8_t)c->pc); c->pc = ea;
		break;
	case 0x40: /* RTI */
		add_cycles(c, 7); c->p = (uint8_t)(pull8(c) | F_B);
		{ uint8_t lo = pull8(c), hi = pull8(c); c->pc = (uint16_t)(lo | ((uint16_t)hi << 8)); }
		check_irq_lines(c);
		break;
	case 0x60: /* RTS */
		add_cycles(c, 7); clear_t(c);
		{ uint8_t lo = pull8(c), hi = pull8(c); c->pc = (uint16_t)((lo | ((uint16_t)hi << 8)) + 1u); }
		break;
	case 0x80: do_bra(c, 1); break;
	case 0xa0: add_cycles(c, 2); clear_t(c); c->y = fetch8(c); set_nz(c, c->y); break;
	case 0xc0: add_cycles(c, 2); op_cmp(c, c->y, fetch8(c)); break;
	case 0xe0: add_cycles(c, 2); op_cmp(c, c->x, fetch8(c)); break;

	case 0x10: do_bra(c, !(c->p & F_N)); break;
	case 0x30: do_bra(c, (c->p & F_N) != 0); break;
	case 0x50: do_bra(c, !(c->p & F_V)); break;
	case 0x70: do_bra(c, (c->p & F_V) != 0); break;
	case 0x90: do_bra(c, !(c->p & F_C)); break;
	case 0xb0: do_bra(c, (c->p & F_C) != 0); break;
	case 0xd0: do_bra(c, !(c->p & F_Z)); break;
	case 0xf0: do_bra(c, (c->p & F_Z) != 0); break;

	/* x1 */
	case 0x01: add_cycles(c, 7); op_ora(c, prog_r8(c, ea_idx(c))); break;
	case 0x21: add_cycles(c, 7); op_and(c, prog_r8(c, ea_idx(c))); break;
	case 0x41: add_cycles(c, 7); op_eor(c, prog_r8(c, ea_idx(c))); break;
	case 0x61: add_cycles(c, 7); op_adc(c, prog_r8(c, ea_idx(c))); break;
	case 0x81: add_cycles(c, 7); clear_t(c); prog_w8(c, ea_idx(c), c->a); break;
	case 0xa1: add_cycles(c, 7); clear_t(c); c->a = prog_r8(c, ea_idx(c)); set_nz(c, c->a); break;
	case 0xc1: add_cycles(c, 7); op_cmp(c, c->a, prog_r8(c, ea_idx(c))); break;
	case 0xe1: add_cycles(c, 7); op_sbc(c, prog_r8(c, ea_idx(c))); break;

	case 0x11: add_cycles(c, 7); op_ora(c, prog_r8(c, ea_idy(c))); break;
	case 0x31: add_cycles(c, 7); op_and(c, prog_r8(c, ea_idy(c))); break;
	case 0x51: add_cycles(c, 7); op_eor(c, prog_r8(c, ea_idy(c))); break;
	case 0x71: add_cycles(c, 7); op_adc(c, prog_r8(c, ea_idy(c))); break;
	case 0x91: add_cycles(c, 7); clear_t(c); prog_w8(c, ea_idy(c), c->a); break;
	case 0xb1: add_cycles(c, 7); clear_t(c); c->a = prog_r8(c, ea_idy(c)); set_nz(c, c->a); break;
	case 0xd1: add_cycles(c, 7); op_cmp(c, c->a, prog_r8(c, ea_idy(c))); break;
	case 0xf1: add_cycles(c, 7); op_sbc(c, prog_r8(c, ea_idy(c))); break;

	/* x2 */
	case 0x02: add_cycles(c, 3); clear_t(c); tmp = c->x; c->x = c->y; c->y = tmp; break;
	case 0x22: add_cycles(c, 3); clear_t(c); tmp = c->x; c->x = c->a; c->a = tmp; break;
	case 0x42: add_cycles(c, 3); clear_t(c); tmp = c->y; c->y = c->a; c->a = tmp; break;
	case 0x62: add_cycles(c, 2); clear_t(c); c->a = 0; break;
	case 0x82: add_cycles(c, 2); clear_t(c); c->x = 0; break;
	case 0xa2: add_cycles(c, 2); clear_t(c); c->x = fetch8(c); set_nz(c, c->x); break;
	case 0xc2: add_cycles(c, 2); clear_t(c); c->y = 0; break;
	case 0xe2: add_cycles(c, 2); clear_t(c); break;

	case 0x12: add_cycles(c, 7); op_ora(c, prog_r8(c, ea_zpi(c))); break;
	case 0x32: add_cycles(c, 7); op_and(c, prog_r8(c, ea_zpi(c))); break;
	case 0x52: add_cycles(c, 7); op_eor(c, prog_r8(c, ea_zpi(c))); break;
	case 0x72: add_cycles(c, 7); op_adc(c, prog_r8(c, ea_zpi(c))); break;
	case 0x92: add_cycles(c, 7); clear_t(c); prog_w8(c, ea_zpi(c), c->a); break;
	case 0xb2: add_cycles(c, 7); clear_t(c); c->a = prog_r8(c, ea_zpi(c)); set_nz(c, c->a); break;
	case 0xd2: add_cycles(c, 7); op_cmp(c, c->a, prog_r8(c, ea_zpi(c))); break;
	case 0xf2: add_cycles(c, 7); op_sbc(c, prog_r8(c, ea_zpi(c))); break;

	/* x3 */
	case 0x03: add_cycles(c, 5); clear_t(c); (void)fetch8(c); break; /* ST0 */
	case 0x13: add_cycles(c, 5); clear_t(c); (void)fetch8(c); break; /* ST1 */
	case 0x23: add_cycles(c, 5); clear_t(c); (void)fetch8(c); break; /* ST2 */
	case 0x33: add_cycles(c, 2); clear_t(c); break;
	case 0x43: /* TMA */
		add_cycles(c, 4); clear_t(c); imm = fetch8(c);
		for (int i = 0; i < 8; i++) if (imm & (1u << i)) c->a = c->mmr[i];
		break;
	case 0x53: /* TAM */
		add_cycles(c, 5); clear_t(c); imm = fetch8(c);
		for (int i = 0; i < 8; i++) if (imm & (1u << i)) c->mmr[i] = c->a;
		break;
	case 0x63: add_cycles(c, 4); clear_t(c); break;
	case 0x73: op_block_xfer(c, 0); break; /* TII */
	case 0x83: add_cycles(c, 7); imm = fetch8(c); op_tst(c, imm, prog_r8z(c, ea_zpg(c))); break;
	case 0x93: add_cycles(c, 8); imm = fetch8(c); op_tst(c, imm, prog_r8(c, ea_abs(c))); break;
	case 0xa3: add_cycles(c, 7); imm = fetch8(c); op_tst(c, imm, prog_r8z(c, ea_zpx(c))); break;
	case 0xb3: add_cycles(c, 8); imm = fetch8(c); op_tst(c, imm, prog_r8(c, ea_abx(c))); break;
	case 0xc3: op_block_xfer(c, 1); break; /* TDD */
	case 0xd3: op_block_xfer(c, 2); break; /* TIN */
	case 0xe3: op_block_xfer(c, 3); break; /* TIA */
	case 0xf3: op_block_xfer(c, 4); break; /* TAI */

	/* x4 */
	case 0x04: add_cycles(c, 6); ea = ea_zpg(c); prog_w8z(c, ea, op_tsb(c, prog_r8z(c, ea))); break;
	case 0x24: add_cycles(c, 4); op_bit(c, prog_r8z(c, ea_zpg(c))); break;
	case 0x44: /* BSR */
		push8(c, (uint8_t)(c->pc >> 8)); push8(c, (uint8_t)c->pc);
		add_cycles(c, 4); do_bra(c, 1);
		break;
	case 0x64: add_cycles(c, 4); clear_t(c); prog_w8z(c, ea_zpg(c), 0); break;
	case 0x84: add_cycles(c, 4); clear_t(c); prog_w8z(c, ea_zpg(c), c->y); break;
	case 0xa4: add_cycles(c, 4); clear_t(c); c->y = prog_r8z(c, ea_zpg(c)); set_nz(c, c->y); break;
	case 0xc4: add_cycles(c, 4); op_cmp(c, c->y, prog_r8z(c, ea_zpg(c))); break;
	case 0xe4: add_cycles(c, 4); op_cmp(c, c->x, prog_r8z(c, ea_zpg(c))); break;

	case 0x14: add_cycles(c, 6); ea = ea_zpg(c); prog_w8z(c, ea, op_trb(c, prog_r8z(c, ea))); break;
	case 0x34: add_cycles(c, 4); op_bit(c, prog_r8z(c, ea_zpx(c))); break;
	case 0x54: add_cycles(c, 3); c->clocks_per_cycle = 4; break; /* CSL */
	case 0x74: add_cycles(c, 4); clear_t(c); prog_w8z(c, ea_zpx(c), 0); break;
	case 0x94: add_cycles(c, 4); clear_t(c); prog_w8z(c, ea_zpx(c), c->y); break;
	case 0xb4: add_cycles(c, 4); clear_t(c); c->y = prog_r8z(c, ea_zpx(c)); set_nz(c, c->y); break;
	case 0xd4: add_cycles(c, 3); c->clocks_per_cycle = 1; break; /* CSH */
	case 0xf4: add_cycles(c, 2); c->p |= F_T; break; /* SET */

	/* x5 */
	case 0x05: add_cycles(c, 4); op_ora(c, prog_r8z(c, ea_zpg(c))); break;
	case 0x25: add_cycles(c, 4); op_and(c, prog_r8z(c, ea_zpg(c))); break;
	case 0x45: add_cycles(c, 4); op_eor(c, prog_r8z(c, ea_zpg(c))); break;
	case 0x65: add_cycles(c, 4); op_adc(c, prog_r8z(c, ea_zpg(c))); break;
	case 0x85: add_cycles(c, 4); clear_t(c); prog_w8z(c, ea_zpg(c), c->a); break;
	case 0xa5: add_cycles(c, 4); clear_t(c); c->a = prog_r8z(c, ea_zpg(c)); set_nz(c, c->a); break;
	case 0xc5: add_cycles(c, 4); op_cmp(c, c->a, prog_r8z(c, ea_zpg(c))); break;
	case 0xe5: add_cycles(c, 4); op_sbc(c, prog_r8z(c, ea_zpg(c))); break;

	case 0x15: add_cycles(c, 4); op_ora(c, prog_r8z(c, ea_zpx(c))); break;
	case 0x35: add_cycles(c, 4); op_and(c, prog_r8z(c, ea_zpx(c))); break;
	case 0x55: add_cycles(c, 4); op_eor(c, prog_r8z(c, ea_zpx(c))); break;
	case 0x75: add_cycles(c, 4); op_adc(c, prog_r8z(c, ea_zpx(c))); break;
	case 0x95: add_cycles(c, 4); clear_t(c); prog_w8z(c, ea_zpx(c), c->a); break;
	case 0xb5: add_cycles(c, 4); clear_t(c); c->a = prog_r8z(c, ea_zpx(c)); set_nz(c, c->a); break;
	case 0xd5: add_cycles(c, 4); op_cmp(c, c->a, prog_r8z(c, ea_zpx(c))); break;
	case 0xf5: add_cycles(c, 4); op_sbc(c, prog_r8z(c, ea_zpx(c))); break;

	/* x6 */
	case 0x06: add_cycles(c, 6); ea = ea_zpg(c); prog_w8z(c, ea, op_asl(c, prog_r8z(c, ea))); break;
	case 0x26: add_cycles(c, 6); ea = ea_zpg(c); prog_w8z(c, ea, op_rol(c, prog_r8z(c, ea))); break;
	case 0x46: add_cycles(c, 6); ea = ea_zpg(c); prog_w8z(c, ea, op_lsr(c, prog_r8z(c, ea))); break;
	case 0x66: add_cycles(c, 6); ea = ea_zpg(c); prog_w8z(c, ea, op_ror(c, prog_r8z(c, ea))); break;
	case 0x86: add_cycles(c, 4); clear_t(c); prog_w8z(c, ea_zpg(c), c->x); break;
	case 0xa6: add_cycles(c, 4); clear_t(c); c->x = prog_r8z(c, ea_zpg(c)); set_nz(c, c->x); break;
	case 0xc6: add_cycles(c, 6); ea = ea_zpg(c); prog_w8z(c, ea, op_dec(c, prog_r8z(c, ea))); break;
	case 0xe6: add_cycles(c, 6); ea = ea_zpg(c); prog_w8z(c, ea, op_inc(c, prog_r8z(c, ea))); break;

	case 0x16: add_cycles(c, 6); ea = ea_zpx(c); prog_w8z(c, ea, op_asl(c, prog_r8z(c, ea))); break;
	case 0x36: add_cycles(c, 6); ea = ea_zpx(c); prog_w8z(c, ea, op_rol(c, prog_r8z(c, ea))); break;
	case 0x56: add_cycles(c, 6); ea = ea_zpx(c); prog_w8z(c, ea, op_lsr(c, prog_r8z(c, ea))); break;
	case 0x76: add_cycles(c, 6); ea = ea_zpx(c); prog_w8z(c, ea, op_ror(c, prog_r8z(c, ea))); break;
	case 0x96: add_cycles(c, 4); clear_t(c); prog_w8z(c, ea_zpy(c), c->x); break;
	case 0xb6: add_cycles(c, 4); clear_t(c); c->x = prog_r8z(c, ea_zpy(c)); set_nz(c, c->x); break;
	case 0xd6: add_cycles(c, 6); ea = ea_zpx(c); prog_w8z(c, ea, op_dec(c, prog_r8z(c, ea))); break;
	case 0xf6: add_cycles(c, 6); ea = ea_zpx(c); prog_w8z(c, ea, op_inc(c, prog_r8z(c, ea))); break;

	/* x7: RMB0-7 / SMB0-7 */
	case 0x07: case 0x17: case 0x27: case 0x37: case 0x47: case 0x57: case 0x67: case 0x77:
		add_cycles(c, 7); clear_t(c); ea = ea_zpg(c);
		prog_w8z(c, ea, (uint8_t)(prog_r8z(c, ea) & ~(1u << (op >> 4))));
		break;
	case 0x87: case 0x97: case 0xa7: case 0xb7: case 0xc7: case 0xd7: case 0xe7: case 0xf7:
		add_cycles(c, 7); clear_t(c); ea = ea_zpg(c);
		prog_w8z(c, ea, (uint8_t)(prog_r8z(c, ea) | (1u << ((op >> 4) & 7u))));
		break;

	/* x8 */
	case 0x08: add_cycles(c, 3); clear_t(c); push8(c, c->p); break;
	case 0x28: add_cycles(c, 4); c->p = (uint8_t)(pull8(c) | F_B); check_irq_lines(c); break;
	case 0x48: add_cycles(c, 3); clear_t(c); push8(c, c->a); break;
	case 0x68: add_cycles(c, 4); clear_t(c); c->a = pull8(c); set_nz(c, c->a); break;
	case 0x88: add_cycles(c, 2); clear_t(c); c->y--; set_nz(c, c->y); break;
	case 0xa8: add_cycles(c, 2); clear_t(c); c->y = c->a; set_nz(c, c->y); break;
	case 0xc8: add_cycles(c, 2); clear_t(c); c->y++; set_nz(c, c->y); break;
	case 0xe8: add_cycles(c, 2); clear_t(c); c->x++; set_nz(c, c->x); break;

	case 0x18: add_cycles(c, 2); clear_t(c); c->p &= (uint8_t)~F_C; break;
	case 0x38: add_cycles(c, 2); clear_t(c); c->p |= F_C; break;
	case 0x58: add_cycles(c, 2); clear_t(c); if (c->p & F_I) { c->p &= (uint8_t)~F_I; check_irq_lines(c); } break;
	case 0x78: add_cycles(c, 2); clear_t(c); c->p |= F_I; break;
	case 0x98: add_cycles(c, 2); clear_t(c); c->a = c->y; set_nz(c, c->a); break;
	case 0xb8: add_cycles(c, 2); clear_t(c); c->p &= (uint8_t)~F_V; break;
	case 0xd8: add_cycles(c, 2); clear_t(c); c->p &= (uint8_t)~F_D; break;
	case 0xf8: add_cycles(c, 2); clear_t(c); c->p |= F_D; break;

	/* x9 */
	case 0x09: add_cycles(c, 2); op_ora(c, fetch8(c)); break;
	case 0x29: add_cycles(c, 2); op_and(c, fetch8(c)); break;
	case 0x49: add_cycles(c, 2); op_eor(c, fetch8(c)); break;
	case 0x69: add_cycles(c, 2); op_adc(c, fetch8(c)); break;
	case 0x89: add_cycles(c, 2); op_bit(c, fetch8(c)); break;
	case 0xa9: add_cycles(c, 2); clear_t(c); c->a = fetch8(c); set_nz(c, c->a); break;
	case 0xc9: add_cycles(c, 2); op_cmp(c, c->a, fetch8(c)); break;
	case 0xe9: add_cycles(c, 2); op_sbc(c, fetch8(c)); break;

	case 0x19: add_cycles(c, 5); op_ora(c, prog_r8(c, ea_aby(c))); break;
	case 0x39: add_cycles(c, 5); op_and(c, prog_r8(c, ea_aby(c))); break;
	case 0x59: add_cycles(c, 5); op_eor(c, prog_r8(c, ea_aby(c))); break;
	case 0x79: add_cycles(c, 5); op_adc(c, prog_r8(c, ea_aby(c))); break;
	case 0x99: add_cycles(c, 5); clear_t(c); prog_w8(c, ea_aby(c), c->a); break;
	case 0xb9: add_cycles(c, 5); clear_t(c); c->a = prog_r8(c, ea_aby(c)); set_nz(c, c->a); break;
	case 0xd9: add_cycles(c, 5); op_cmp(c, c->a, prog_r8(c, ea_aby(c))); break;
	case 0xf9: add_cycles(c, 5); op_sbc(c, prog_r8(c, ea_aby(c))); break;

	/* xA */
	case 0x0a: add_cycles(c, 2); c->a = op_asl(c, c->a); break;
	case 0x2a: add_cycles(c, 2); c->a = op_rol(c, c->a); break;
	case 0x4a: add_cycles(c, 2); c->a = op_lsr(c, c->a); break;
	case 0x6a: add_cycles(c, 2); c->a = op_ror(c, c->a); break;
	case 0x8a: add_cycles(c, 2); clear_t(c); c->a = c->x; set_nz(c, c->a); break;
	case 0xaa: add_cycles(c, 2); clear_t(c); c->x = c->a; set_nz(c, c->x); break;
	case 0xca: add_cycles(c, 2); clear_t(c); c->x--; set_nz(c, c->x); break;
	case 0xea: add_cycles(c, 2); clear_t(c); break;

	case 0x1a: add_cycles(c, 2); c->a = op_inc(c, c->a); break;
	case 0x3a: add_cycles(c, 2); c->a = op_dec(c, c->a); break;
	case 0x5a: add_cycles(c, 3); clear_t(c); push8(c, c->y); break;
	case 0x7a: add_cycles(c, 4); clear_t(c); c->y = pull8(c); set_nz(c, c->y); break;
	case 0x9a: add_cycles(c, 2); clear_t(c); c->sp = c->x; break;
	case 0xba: add_cycles(c, 2); clear_t(c); c->x = c->sp; set_nz(c, c->x); break;
	case 0xda: add_cycles(c, 3); clear_t(c); push8(c, c->x); break;
	case 0xfa: add_cycles(c, 4); clear_t(c); c->x = pull8(c); set_nz(c, c->x); break;

	/* xB: all 2-cycle NOPs */
	case 0x0b: case 0x1b: case 0x2b: case 0x3b: case 0x4b: case 0x5b: case 0x6b: case 0x7b:
	case 0x8b: case 0x9b: case 0xab: case 0xbb: case 0xcb: case 0xdb: case 0xeb: case 0xfb:
		add_cycles(c, 2); clear_t(c); break;

	/* xC */
	case 0x0c: add_cycles(c, 7); ea = ea_abs(c); prog_w8(c, ea, op_tsb(c, prog_r8(c, ea))); break;
	case 0x2c: add_cycles(c, 5); op_bit(c, prog_r8(c, ea_abs(c))); break;
	case 0x4c: add_cycles(c, 4); ea = ea_abs(c); clear_t(c); c->pc = ea; break;
	case 0x6c: add_cycles(c, 7); ea = ea_ind(c); clear_t(c); c->pc = ea; break;
	case 0x8c: add_cycles(c, 5); clear_t(c); prog_w8(c, ea_abs(c), c->y); break;
	case 0xac: add_cycles(c, 5); clear_t(c); c->y = prog_r8(c, ea_abs(c)); set_nz(c, c->y); break;
	case 0xcc: add_cycles(c, 5); op_cmp(c, c->y, prog_r8(c, ea_abs(c))); break;
	case 0xec: add_cycles(c, 5); op_cmp(c, c->x, prog_r8(c, ea_abs(c))); break;

	case 0x1c: add_cycles(c, 7); ea = ea_abs(c); prog_w8(c, ea, op_trb(c, prog_r8(c, ea))); break;
	case 0x3c: add_cycles(c, 5); op_bit(c, prog_r8(c, ea_abx(c))); break;
	case 0x5c: case 0xdc: case 0xfc: add_cycles(c, 2); clear_t(c); break;
	case 0x7c: add_cycles(c, 7); ea = ea_iax(c); clear_t(c); c->pc = ea; break;
	case 0x9c: add_cycles(c, 5); clear_t(c); prog_w8(c, ea_abs(c), 0); break;
	case 0xbc: add_cycles(c, 5); clear_t(c); c->y = prog_r8(c, ea_abx(c)); set_nz(c, c->y); break;

	/* xD */
	case 0x0d: add_cycles(c, 5); op_ora(c, prog_r8(c, ea_abs(c))); break;
	case 0x2d: add_cycles(c, 5); op_and(c, prog_r8(c, ea_abs(c))); break;
	case 0x4d: add_cycles(c, 5); op_eor(c, prog_r8(c, ea_abs(c))); break;
	case 0x6d: add_cycles(c, 5); op_adc(c, prog_r8(c, ea_abs(c))); break;
	case 0x8d: add_cycles(c, 5); clear_t(c); prog_w8(c, ea_abs(c), c->a); break;
	case 0xad: add_cycles(c, 5); clear_t(c); c->a = prog_r8(c, ea_abs(c)); set_nz(c, c->a); break;
	case 0xcd: add_cycles(c, 5); op_cmp(c, c->a, prog_r8(c, ea_abs(c))); break;
	case 0xed: add_cycles(c, 5); op_sbc(c, prog_r8(c, ea_abs(c))); break;

	case 0x1d: add_cycles(c, 5); op_ora(c, prog_r8(c, ea_abx(c))); break;
	case 0x3d: add_cycles(c, 5); op_and(c, prog_r8(c, ea_abx(c))); break;
	case 0x5d: add_cycles(c, 5); op_eor(c, prog_r8(c, ea_abx(c))); break;
	case 0x7d: add_cycles(c, 5); op_adc(c, prog_r8(c, ea_abx(c))); break;
	case 0x9d: add_cycles(c, 5); clear_t(c); prog_w8(c, ea_abx(c), c->a); break;
	case 0xbd: add_cycles(c, 5); clear_t(c); c->a = prog_r8(c, ea_abx(c)); set_nz(c, c->a); break;
	case 0xdd: add_cycles(c, 5); op_cmp(c, c->a, prog_r8(c, ea_abx(c))); break;
	case 0xfd: add_cycles(c, 5); op_sbc(c, prog_r8(c, ea_abx(c))); break;

	/* xE */
	case 0x0e: add_cycles(c, 7); ea = ea_abs(c); prog_w8(c, ea, op_asl(c, prog_r8(c, ea))); break;
	case 0x2e: add_cycles(c, 7); ea = ea_abs(c); prog_w8(c, ea, op_rol(c, prog_r8(c, ea))); break;
	case 0x4e: add_cycles(c, 7); ea = ea_abs(c); prog_w8(c, ea, op_lsr(c, prog_r8(c, ea))); break;
	case 0x6e: add_cycles(c, 7); ea = ea_abs(c); prog_w8(c, ea, op_ror(c, prog_r8(c, ea))); break;
	case 0x8e: add_cycles(c, 5); clear_t(c); prog_w8(c, ea_abs(c), c->x); break;
	case 0xae: add_cycles(c, 5); clear_t(c); c->x = prog_r8(c, ea_abs(c)); set_nz(c, c->x); break;
	case 0xce: add_cycles(c, 7); ea = ea_abs(c); prog_w8(c, ea, op_dec(c, prog_r8(c, ea))); break;
	case 0xee: add_cycles(c, 7); ea = ea_abs(c); prog_w8(c, ea, op_inc(c, prog_r8(c, ea))); break;

	case 0x1e: add_cycles(c, 7); ea = ea_abx(c); prog_w8(c, ea, op_asl(c, prog_r8(c, ea))); break;
	case 0x3e: add_cycles(c, 7); ea = ea_abx(c); prog_w8(c, ea, op_rol(c, prog_r8(c, ea))); break;
	case 0x5e: add_cycles(c, 7); ea = ea_abx(c); prog_w8(c, ea, op_lsr(c, prog_r8(c, ea))); break;
	case 0x7e: add_cycles(c, 7); ea = ea_abx(c); prog_w8(c, ea, op_ror(c, prog_r8(c, ea))); break;
	case 0x9e: add_cycles(c, 5); clear_t(c); prog_w8(c, ea_abx(c), 0); break;
	case 0xbe: add_cycles(c, 5); clear_t(c); c->x = prog_r8(c, ea_aby(c)); set_nz(c, c->x); break;
	case 0xde: add_cycles(c, 7); ea = ea_abx(c); prog_w8(c, ea, op_dec(c, prog_r8(c, ea))); break;
	case 0xfe: add_cycles(c, 7); ea = ea_abx(c); prog_w8(c, ea, op_inc(c, prog_r8(c, ea))); break;

	/* xF: BBR0-7 / BBS0-7 */
	case 0x0f: case 0x1f: case 0x2f: case 0x3f: case 0x4f: case 0x5f: case 0x6f: case 0x7f:
		add_cycles(c, 4); tmp = prog_r8z(c, ea_zpg(c));
		do_bra(c, !(tmp & (1u << (op >> 4))));
		break;
	case 0x8f: case 0x9f: case 0xaf: case 0xbf: case 0xcf: case 0xdf: case 0xef: case 0xff:
		add_cycles(c, 4); tmp = prog_r8z(c, ea_zpg(c));
		do_bra(c, (tmp & (1u << ((op >> 4) & 7u))) != 0);
		break;
	}
}

/* --- Public API ---------------------------------------------------------------------------------------------- */

void gb_h6280_init(gb_h6280 *c, void *ctx,
	uint8_t (*read8)(void *ctx, uint32_t addr21),
	void (*write8)(void *ctx, uint32_t addr21, uint8_t data))
{
	memset(c, 0, sizeof(*c));
	c->ctx = ctx;
	c->read8 = read8;
	c->write8 = write8;
	gb_h6280_reset(c);
}

void gb_h6280_reset(gb_h6280 *c)
{
	c->ppc = 0;
	c->pc = 0;
	c->a = 0;
	c->x = 0;
	c->y = 0;
	c->p = F_I | F_B;
	c->sp = 0xffu;
	memset(c->mmr, 0, sizeof(c->mmr));
	c->irq_mask = 0;
	c->timer_status = 0;
	c->timer_value = 0;
	c->timer_load = 128 * 1024;
	c->clocks_per_cycle = 4; /* low speed mode at reset */
	c->nmi_state = 0;
	c->irq_state[0] = c->irq_state[1] = c->irq_state[2] = 0;
	c->irq_pending = 0;
	c->io_buffer = 0;
	c->icount = 0;
	c->total_cycles = 0;

	const uint8_t lo = prog_r8(c, VEC_RESET);
	const uint8_t hi = prog_r8(c, VEC_RESET + 1);
	c->pc = (uint16_t)(lo | ((uint16_t)hi << 8));
}

void gb_h6280_set_irq(gb_h6280 *c, int line, int asserted)
{
	const uint8_t st = asserted ? 1u : 0u;
	if (line == GB_H6280_NMI)
	{
		if (!st)
			return;
		c->nmi_state = 1;
		check_irq_lines(c);
	}
	else if (line >= 0 && line < 3)
	{
		if (c->irq_state[line] == st)
			return;
		c->irq_state[line] = st;
		check_irq_lines(c);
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

		if (c->irq_pending)
		{
			if (c->irq_pending == 1)
			{
				if ((c->p & F_I) == 0)
				{
					c->irq_pending--;
					check_and_take_irq(c);
				}
			}
			else
			{
				c->irq_pending--;
			}
		}

		if (c->timer_status)
		{
			if (c->timer_value <= 0)
			{
				if (!c->irq_pending)
					c->irq_pending = 1;
				while (c->timer_value <= 0)
					c->timer_value += c->timer_load;
				gb_h6280_set_irq(c, GB_H6280_TIMER, 1);
			}
		}
	} while (c->icount > 0);

	return (int)(c->total_cycles - start);
}
