/*
    Name:        h6280.h
    Description: Hudson Soft HuC6280 CPU core in C11 (for Gun Ball's sound board, 2.685 MHz)
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
    After MAME 0.289's src/devices/cpu/h6280/h6280.cpp and h6280.h (BSD-3-Clause, Bryan McPhail).
*/
#ifndef GUNBALL_H6280_H
#define GUNBALL_H6280_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
	GB_H6280_IRQ1  = 0,    /* vector 0xFFF8 (mask bit 1: 0x02) - DECO 146 sound latch */
	GB_H6280_IRQ2  = 1,    /* vector 0xFFF6 (mask bit 0: 0x01) - YM2151 IRQ */
	GB_H6280_TIMER = 2,    /* vector 0xFFFA (mask bit 2: 0x04) - internal timer */
	GB_H6280_NMI   = 3     /* vector 0xFFFC */
};

typedef struct gb_h6280 gb_h6280;

struct gb_h6280 {
	uint16_t pc;
	uint16_t ppc;
	uint8_t sp;                /* low byte of stack pointer (page 0x01xx) */
	uint8_t a, x, y, p;
	uint8_t mmr[8];            /* MPR0..MPR7: 8 KB bank selectors into 21-bit bus */
	uint8_t irq_mask;          /* 1 = masked (bit 0: IRQ2, bit 1: IRQ1, bit 2: TIMER) */
	uint8_t timer_status;
	uint8_t clocks_per_cycle;  /* 4 = low speed (CSL), 1 = high speed (CSH) */
	int32_t timer_value;
	int32_t timer_load;
	uint8_t nmi_state;
	uint8_t irq_state[3];
	uint8_t irq_pending;
	uint8_t io_buffer;

	int icount;                /* remaining clocks in current run() slice */
	uint64_t total_cycles;     /* total HuC6280 clocks executed (at 2.685 MHz) */

	/* 21-bit physical memory callbacks (outside internal I/O 0x1FE800-0x1FF7FF) */
	void *ctx;
	uint8_t (*read8)(void *ctx, uint32_t addr21);
	void (*write8)(void *ctx, uint32_t addr21, uint8_t data);
};

void gb_h6280_init(gb_h6280 *c, void *ctx,
	uint8_t (*read8)(void *ctx, uint32_t addr21),
	void (*write8)(void *ctx, uint32_t addr21, uint8_t data));
void gb_h6280_reset(gb_h6280 *c);
void gb_h6280_set_irq(gb_h6280 *c, int line, int asserted);

/* Executes at least 'cycles' HuC6280 clocks (matching MAME's execute_run); returns actual clocks consumed. */
int gb_h6280_run(gb_h6280 *c, int cycles);

/* Current HuC6280 clock during a memory callback inside gb_h6280_run() */
static inline uint64_t gb_h6280_now(const gb_h6280 *c)
{
	return c->total_cycles;
}

#ifdef __cplusplus
}
#endif

#endif
