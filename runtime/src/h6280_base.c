/*
    Name:        h6280_base.c
    Description: Hudson Soft HuC6280 bus, internal I/O (timer, IRQ mask/status), reset, and interrupt dispatch
                 shared by the AOT sound program (src/sound_h6280.c) and reference interpreter (h6280.c)
    Version:     0.1.0
    Created:     28-11-2026

    license:BSD-3-Clause
    After MAME 0.289's src/devices/cpu/h6280/h6280.cpp (BSD-3-Clause, Bryan McPhail).
*/
#include "gunball/h6280_ops.h"

#include <string.h>

/* --- Internal I/O (h6280.cpp: internal_map 0x1FE800-0x1FF7FF) ------------------------------------------------ */

uint8_t gb_h6280_bus_read21(gb_h6280 *c, uint32_t addr21)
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

void gb_h6280_bus_write21(gb_h6280 *c, uint32_t addr21, uint8_t data)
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
			h6280_check_irq_lines(c);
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

/* --- Interrupt dispatch -------------------------------------------------------------------------------------- */

static void do_interrupt(gb_h6280 *c, uint16_t vector)
{
	h6280_add_cycles(c, 7);
	h6280_push8(c, (uint8_t)(c->pc >> 8));
	h6280_push8(c, (uint8_t)(c->pc & 0xffu));
	c->p &= (uint8_t)~H6280_F_B;
	h6280_push8(c, c->p);
	c->p = (uint8_t)((c->p & ~H6280_F_D) | H6280_F_I);
	const uint8_t lo = h6280_r8(c, vector);
	const uint8_t hi = h6280_r8(c, (uint16_t)(vector + 1u));
	c->pc = (uint16_t)(lo | ((uint16_t)hi << 8));
}

void gb_h6280_check_and_take_irq(gb_h6280 *c)
{
	if (c->nmi_state)
	{
		c->nmi_state = 0;
		do_interrupt(c, H6280_VEC_NMI);
	}
	else if ((c->p & H6280_F_I) == 0)
	{
		if (c->irq_state[GB_H6280_TIMER] && !(c->irq_mask & 4u))
			do_interrupt(c, H6280_VEC_TIMER);
		else if (c->irq_state[GB_H6280_IRQ1] && !(c->irq_mask & 2u))
			do_interrupt(c, H6280_VEC_IRQ1);
		else if (c->irq_state[GB_H6280_IRQ2] && !(c->irq_mask & 1u))
			do_interrupt(c, H6280_VEC_IRQ2);
	}
}

/* --- Lifecycle ----------------------------------------------------------------------------------------------- */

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
	c->p = H6280_F_I | H6280_F_B;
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

	const uint8_t lo = h6280_r8(c, H6280_VEC_RESET);
	const uint8_t hi = h6280_r8(c, H6280_VEC_RESET + 1);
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
		h6280_check_irq_lines(c);
	}
	else if (line >= 0 && line < 3)
	{
		if (c->irq_state[line] == st)
			return;
		c->irq_state[line] = st;
		h6280_check_irq_lines(c);
	}
}
