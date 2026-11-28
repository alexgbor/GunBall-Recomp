/*
    Name:        h6280_ops.h
    Description: Shared inline HuC6280 execution primitives for both the ahead-of-time translated sound program
                 (src/sound_h6280.c) and the reference interpreter (runtime/src/h6280.c)
    Version:     0.1.0
    Created:     28-11-2026

    license:BSD-3-Clause
    After MAME 0.289's src/devices/cpu/h6280/h6280.cpp (BSD-3-Clause, Bryan McPhail).
*/
#ifndef GUNBALL_H6280_OPS_H
#define GUNBALL_H6280_OPS_H

#include "gunball/h6280.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
	H6280_F_C = 0x01,
	H6280_F_Z = 0x02,
	H6280_F_I = 0x04,
	H6280_F_D = 0x08,
	H6280_F_B = 0x10,
	H6280_F_T = 0x20,
	H6280_F_V = 0x40,
	H6280_F_N = 0x80
};

enum {
	H6280_VEC_IRQ2  = 0xfff6,
	H6280_VEC_IRQ1  = 0xfff8,
	H6280_VEC_TIMER = 0xfffa,
	H6280_VEC_NMI   = 0xfffc,
	H6280_VEC_RESET = 0xfffe
};

uint8_t gb_h6280_bus_read21(gb_h6280 *c, uint32_t addr21);
void gb_h6280_bus_write21(gb_h6280 *c, uint32_t addr21, uint8_t data);
void gb_h6280_check_and_take_irq(gb_h6280 *c);

static inline void h6280_add_cycles(gb_h6280 *c, int cyc)
{
	const int clks = cyc * (int)c->clocks_per_cycle;
	c->icount -= clks;
	c->timer_value -= clks;
	c->total_cycles += (uint64_t)clks;
}

static inline uint32_t h6280_translate(const gb_h6280 *c, uint16_t addr)
{
	return ((uint32_t)c->mmr[(addr >> 13) & 7u] << 13) | (uint32_t)(addr & 0x1fffu);
}

static inline void h6280_check_irq_lines(gb_h6280 *c)
{
	if (!c->irq_pending)
		c->irq_pending = 2;
}

static inline void h6280_check_vdc_vce_penalty(gb_h6280 *c, uint16_t addr)
{
	if ((h6280_translate(c, addr) & 0x1ff800u) == 0x1fe000u)
		h6280_add_cycles(c, 1);
}

static inline uint8_t h6280_r8(gb_h6280 *c, uint16_t addr)
{
	h6280_check_vdc_vce_penalty(c, addr);
	return gb_h6280_bus_read21(c, h6280_translate(c, addr));
}

static inline void h6280_w8(gb_h6280 *c, uint16_t addr, uint8_t data)
{
	h6280_check_vdc_vce_penalty(c, addr);
	gb_h6280_bus_write21(c, h6280_translate(c, addr), data);
}

static inline uint8_t h6280_r8z(gb_h6280 *c, uint16_t addr)
{
	return gb_h6280_bus_read21(c, ((uint32_t)c->mmr[1] << 13) | (addr & 0x1fffu));
}

static inline void h6280_w8z(gb_h6280 *c, uint16_t addr, uint8_t data)
{
	gb_h6280_bus_write21(c, ((uint32_t)c->mmr[1] << 13) | (addr & 0x1fffu), data);
}

static inline uint16_t h6280_r16(gb_h6280 *c, uint16_t addr)
{
	const uint8_t lo = gb_h6280_bus_read21(c, h6280_translate(c, addr));
	const uint8_t hi = gb_h6280_bus_read21(c, h6280_translate(c, (uint16_t)(addr + 1u)));
	return (uint16_t)(lo | ((uint16_t)hi << 8));
}

static inline uint16_t h6280_r16_ind(gb_h6280 *c, uint16_t ptr)
{
	const uint8_t lo = h6280_r8(c, ptr);
	const uint8_t hi = h6280_r8(c, (uint16_t)(ptr + 1u));
	return (uint16_t)(lo | ((uint16_t)hi << 8));
}

static inline uint16_t h6280_r16z(gb_h6280 *c, uint16_t addr)
{
	const uint32_t base = (uint32_t)c->mmr[1] << 13;
	const uint8_t lo = gb_h6280_bus_read21(c, base | (addr & 0x1fffu));
	const uint16_t next = ((addr & 0xffu) == 0xffu) ? (uint16_t)(addr - 0xffu) : (uint16_t)(addr + 1u);
	const uint8_t hi = gb_h6280_bus_read21(c, base | (next & 0x1fffu));
	return (uint16_t)(lo | ((uint16_t)hi << 8));
}

static inline void h6280_push8(gb_h6280 *c, uint8_t v)
{
	gb_h6280_bus_write21(c, ((uint32_t)c->mmr[1] << 13) | 0x100u | c->sp, v);
	c->sp--;
}

static inline uint8_t h6280_pull8(gb_h6280 *c)
{
	c->sp++;
	return gb_h6280_bus_read21(c, ((uint32_t)c->mmr[1] << 13) | 0x100u | c->sp);
}

static inline void h6280_set_nz(gb_h6280 *c, uint8_t v)
{
	c->p = (uint8_t)((c->p & ~(H6280_F_N | H6280_F_T | H6280_F_Z)) | (v & H6280_F_N) | (v == 0 ? H6280_F_Z : 0));
}

static inline void h6280_clear_t(gb_h6280 *c)
{
	c->p &= (uint8_t)~H6280_F_T;
}

static inline uint8_t h6280_adc_core(gb_h6280 *c, uint8_t lhs, uint8_t rhs)
{
	if (c->p & H6280_F_D)
	{
		const int cy = c->p & H6280_F_C;
		int lo = (lhs & 0x0f) + (rhs & 0x0f) + cy;
		int hi = (lhs & 0xf0) + (rhs & 0xf0);
		c->p &= (uint8_t)~H6280_F_C;
		if (lo > 0x09) { hi += 0x10; lo += 0x06; }
		if (hi > 0x90) { hi += 0x60; }
		if (hi & 0xff00) c->p |= H6280_F_C;
		h6280_add_cycles(c, 1);
		return (uint8_t)((lo & 0x0f) + (hi & 0xf0));
	}
	const int cy = c->p & H6280_F_C;
	const int sum = (int)lhs + (int)rhs + cy;
	c->p &= (uint8_t)~(H6280_F_V | H6280_F_C);
	if ((~(lhs ^ rhs) & (lhs ^ sum)) & H6280_F_N) c->p |= H6280_F_V;
	if (sum & 0xff00) c->p |= H6280_F_C;
	return (uint8_t)sum;
}

static inline void h6280_op_adc(gb_h6280 *c, uint8_t rhs)
{
	if (c->p & H6280_F_T)
	{
		h6280_clear_t(c);
		const uint16_t ea = c->x;
		const uint8_t res = h6280_adc_core(c, h6280_r8z(c, ea), rhs);
		h6280_set_nz(c, res);
		h6280_w8z(c, ea, res);
		h6280_add_cycles(c, 3);
	}
	else
	{
		c->a = h6280_adc_core(c, c->a, rhs);
		h6280_set_nz(c, c->a);
	}
}

static inline uint8_t h6280_sbc_core(gb_h6280 *c, uint8_t lhs, uint8_t rhs)
{
	const int borrow = (c->p & H6280_F_C) ^ H6280_F_C;
	const int sum = (int)lhs - (int)rhs - borrow;
	if (c->p & H6280_F_D)
	{
		int lo = (lhs & 0x0f) - (rhs & 0x0f) - borrow;
		int hi = (lhs & 0xf0) - (rhs & 0xf0);
		c->p &= (uint8_t)~H6280_F_C;
		if (lo & 0xf0) lo -= 6;
		if (lo & 0x80) hi -= 0x10;
		if (hi & 0x0f00) hi -= 0x60;
		if ((sum & 0xff00) == 0) c->p |= H6280_F_C;
		h6280_add_cycles(c, 1);
		return (uint8_t)((lo & 0x0f) + (hi & 0xf0));
	}
	c->p &= (uint8_t)~(H6280_F_V | H6280_F_C);
	if (((lhs ^ rhs) & (lhs ^ sum)) & H6280_F_N) c->p |= H6280_F_V;
	if ((sum & 0xff00) == 0) c->p |= H6280_F_C;
	return (uint8_t)sum;
}

static inline void h6280_op_sbc(gb_h6280 *c, uint8_t rhs)
{
	if (c->p & H6280_F_T)
	{
		h6280_clear_t(c);
		const uint16_t ea = c->x;
		const uint8_t res = h6280_sbc_core(c, h6280_r8z(c, ea), rhs);
		h6280_set_nz(c, res);
		h6280_w8z(c, ea, res);
		h6280_add_cycles(c, 3);
	}
	else
	{
		c->a = h6280_sbc_core(c, c->a, rhs);
		h6280_set_nz(c, c->a);
	}
}

static inline void h6280_op_ora(gb_h6280 *c, uint8_t rhs)
{
	if (c->p & H6280_F_T)
	{
		h6280_clear_t(c);
		const uint16_t ea = c->x;
		const uint8_t res = (uint8_t)(h6280_r8z(c, ea) | rhs);
		h6280_w8z(c, ea, res);
		h6280_set_nz(c, res);
		h6280_add_cycles(c, 3);
	}
	else
	{
		c->a |= rhs;
		h6280_set_nz(c, c->a);
	}
}

static inline void h6280_op_and(gb_h6280 *c, uint8_t rhs)
{
	if (c->p & H6280_F_T)
	{
		h6280_clear_t(c);
		const uint16_t ea = c->x;
		const uint8_t res = (uint8_t)(h6280_r8z(c, ea) & rhs);
		h6280_w8z(c, ea, res);
		h6280_set_nz(c, res);
		h6280_add_cycles(c, 3);
	}
	else
	{
		c->a &= rhs;
		h6280_set_nz(c, c->a);
	}
}

static inline void h6280_op_eor(gb_h6280 *c, uint8_t rhs)
{
	if (c->p & H6280_F_T)
	{
		h6280_clear_t(c);
		const uint16_t ea = c->x;
		const uint8_t res = (uint8_t)(h6280_r8z(c, ea) ^ rhs);
		h6280_w8z(c, ea, res);
		h6280_set_nz(c, res);
		h6280_add_cycles(c, 3);
	}
	else
	{
		c->a ^= rhs;
		h6280_set_nz(c, c->a);
	}
}

static inline void h6280_op_cmp(gb_h6280 *c, uint8_t reg, uint8_t val)
{
	h6280_clear_t(c);
	c->p = (uint8_t)((c->p & ~H6280_F_C) | (reg >= val ? H6280_F_C : 0));
	h6280_set_nz(c, (uint8_t)(reg - val));
}

static inline void h6280_op_bit(gb_h6280 *c, uint8_t val)
{
	c->p = (uint8_t)((c->p & ~(H6280_F_N | H6280_F_V | H6280_F_T | H6280_F_Z))
		| (val & 0x80u ? H6280_F_N : 0)
		| (val & 0x40u ? H6280_F_V : 0)
		| ((val & c->a) ? 0 : H6280_F_Z));
}

static inline void h6280_op_tst(gb_h6280 *c, uint8_t imm, uint8_t val)
{
	c->p = (uint8_t)((c->p & ~(H6280_F_N | H6280_F_V | H6280_F_T | H6280_F_Z))
		| (val & 0x80u ? H6280_F_N : 0)
		| (val & 0x40u ? H6280_F_V : 0)
		| ((val & imm) ? 0 : H6280_F_Z));
}

static inline uint8_t h6280_op_tsb(gb_h6280 *c, uint8_t val)
{
	h6280_clear_t(c);
	c->p = (uint8_t)((c->p & ~(H6280_F_N | H6280_F_V | H6280_F_T | H6280_F_Z))
		| (val & 0x80u ? H6280_F_N : 0)
		| (val & 0x40u ? H6280_F_V : 0)
		| ((val | c->a) ? 0 : H6280_F_Z));
	return (uint8_t)(val | c->a);
}

static inline uint8_t h6280_op_trb(gb_h6280 *c, uint8_t val)
{
	h6280_clear_t(c);
	c->p = (uint8_t)((c->p & ~(H6280_F_N | H6280_F_V | H6280_F_T | H6280_F_Z))
		| (val & 0x80u ? H6280_F_N : 0)
		| (val & 0x40u ? H6280_F_V : 0)
		| ((val & (uint8_t)~c->a) ? 0 : H6280_F_Z));
	return (uint8_t)(val & (uint8_t)~c->a);
}

static inline uint8_t h6280_op_asl(gb_h6280 *c, uint8_t v)
{
	h6280_clear_t(c);
	c->p = (uint8_t)((c->p & ~H6280_F_C) | ((v >> 7) & H6280_F_C));
	v = (uint8_t)(v << 1);
	h6280_set_nz(c, v);
	return v;
}

static inline uint8_t h6280_op_lsr(gb_h6280 *c, uint8_t v)
{
	h6280_clear_t(c);
	c->p = (uint8_t)((c->p & ~H6280_F_C) | (v & H6280_F_C));
	v >>= 1;
	h6280_set_nz(c, v);
	return v;
}

static inline uint8_t h6280_op_rol(gb_h6280 *c, uint8_t v)
{
	h6280_clear_t(c);
	const int t = ((int)v << 1) | (c->p & H6280_F_C);
	c->p = (uint8_t)((c->p & ~H6280_F_C) | ((t >> 8) & H6280_F_C));
	v = (uint8_t)t;
	h6280_set_nz(c, v);
	return v;
}

static inline uint8_t h6280_op_ror(gb_h6280 *c, uint8_t v)
{
	h6280_clear_t(c);
	const int t = (int)v | ((c->p & H6280_F_C) << 8);
	c->p = (uint8_t)((c->p & ~H6280_F_C) | (v & H6280_F_C));
	v = (uint8_t)(t >> 1);
	h6280_set_nz(c, v);
	return v;
}

static inline uint8_t h6280_op_inc(gb_h6280 *c, uint8_t v) { h6280_clear_t(c); v++; h6280_set_nz(c, v); return v; }
static inline uint8_t h6280_op_dec(gb_h6280 *c, uint8_t v) { h6280_clear_t(c); v--; h6280_set_nz(c, v); return v; }

static inline void h6280_op_tma(gb_h6280 *c, uint8_t imm)
{
	for (int i = 0; i < 8; i++)
		if (imm & (1u << i))
			c->a = c->mmr[i];
}

static inline void h6280_op_tam(gb_h6280 *c, uint8_t imm)
{
	for (int i = 0; i < 8; i++)
		if (imm & (1u << i))
			c->mmr[i] = c->a;
}

static inline void h6280_block_xfer(gb_h6280 *c, int mode, uint16_t from, uint16_t to, uint16_t raw_len)
{
	h6280_clear_t(c);
	uint32_t len = raw_len ? (uint32_t)raw_len : 0x10000u;
	h6280_add_cycles(c, (int)(6u * len + 17u));

	int alt = 0;
	while (len--)
	{
		switch (mode)
		{
		case 0: h6280_w8(c, to++, h6280_r8(c, from++)); break;
		case 1: h6280_w8(c, to--, h6280_r8(c, from--)); break;
		case 2: h6280_w8(c, to,   h6280_r8(c, from++)); break;
		case 3: h6280_w8(c, (uint16_t)(to + alt), h6280_r8(c, from++)); alt ^= 1; break;
		case 4: h6280_w8(c, to++, h6280_r8(c, (uint16_t)(from + alt))); alt ^= 1; break;
		}
	}
}

/* Post-instruction interrupt & timer check matching MAME's h6280::execute_run exactly.
   Returns non-zero when the current AOT function must return to gb_h6280_run() (slice exhausted or IRQ taken). */
static inline int h6280_step_end(gb_h6280 *c, uint16_t next_pc)
{
	c->pc = next_pc;

	if (c->irq_pending)
	{
		if (c->irq_pending == 1)
		{
			if ((c->p & H6280_F_I) == 0)
			{
				c->irq_pending--;
				gb_h6280_check_and_take_irq(c);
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

	return (c->icount <= 0) || (c->pc != next_pc);
}

#ifdef __cplusplus
}
#endif

#endif
