/*
    Name:        board.h
    Description: the model of Gun Ball's board (Data East DE-0358-3, MAME's nitrobal) as its 68000 sees it: the bus,
                 the memories, the DECO 146, the VBLANK interrupt, the board's time
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
    After MAME 0.289's src/mame/dataeast/rohga.cpp (BSD-3-Clause, Bryan McPhail): nitrobal_map, rohga_base and
    nitrobal's config, INPUT_PORTS_START( nitrobal ); MAME's screen timing (src/emu/screen.cpp) and scheduler
    (src/emu/schedule.cpp) for the frame's time. See docs/hardware.md.
*/
#ifndef GUNBALL_BOARD_H
#define GUNBALL_BOARD_H

#include <stdint.h>

#include "gunball/deco146.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The 68000's clock: 28 MHz / 2 */
#define GB_CPU_CLOCK 14000000u
/* MAME's times in attoseconds: a 68000 cycle (HZ_TO_ATTOSECONDS(14000000), rounded down as MAME's integer division
   does), a frame (set_refresh_hz(58): 1e18 / 58, rounded down) and the VBLANK (set_vblank_time(529 us)) */
#define GB_ATTOS_PER_CYCLE 71428571428ull
#define GB_ATTOS_PER_FRAME 17241379310344827ull
#define GB_ATTOS_VBLANK 529000000000000ull

#define GB_PROGRAM_SIZE 0x100000u

/* the inputs as the board reads them (MAME's ioports; active low but the VBLANK bit) */
enum {
	GB_SYSTEM_COIN1 = 0x01, GB_SYSTEM_COIN2 = 0x02, GB_SYSTEM_SERVICE = 0x04, GB_SYSTEM_VBLANK = 0x08,
};
#define GB_INPUTS_IDLE 0xFFFFu    /* P1 bits 0-7, P2 bits 8-15 */
#define GB_SYSTEM_IDLE 0x0007u    /* coin 1, coin 2, service (the VBLANK bit is the board's) */
#define GB_DSW_DEFAULT 0x7FFFu    /* MAME's defaults: SW1 0xFF, SW2 0x7F (demo sounds on) */
#define GB_DSW3_IDLE 0x00FFu      /* player 3 and coin 3 (read at 320000) */

typedef struct gb_board {
	const uint8_t *program;        /* the 68000's 1 MB, big-endian */

	uint8_t ram[0x10000];          /* work RAM, FEC000-FF3FFF then FF8000-FFFFFF, the other way round: gb_work_ram_at */
	uint8_t pf1[0x1000], pf2[0x800], pf3[0x800], pf4[0x800];    /* the tilegens' playfields */
	uint8_t rowscroll[4][0x800];
	uint16_t pf12_control[8], pf34_control[8];                   /* tilegen 1 and 2's control registers */
	uint8_t spriteram[2][0x800], spritebuffer[2][0x800];         /* the sprite chips' RAM, and what their DMA copied */
	uint8_t paletteram[0x2000];
	uint8_t palette_dirty[0x800];
	uint32_t palette[0x800];       /* the colours made visible by the palette DMA: 0x00RRGGBB */
	uint16_t priority;             /* 320000 */

	gb_deco146 deco146;

	/* the inputs (as MAME's ports read them) */
	uint16_t inputs, system, dsw, dsw3;

	/* the 68000's IRQ 6 line (irq6_line_assert at each VBLANK, cleared by a write to 320004) */
	int irq6;

	/* the board's time: the 68000's cycles since power-on, which the host keeps (gb_board_now) */
	uint64_t (*now)(void);
	uint64_t vblank_end_cycle;     /* the first cycle no longer in the VBLANK that began last */
	uint64_t frame;                /* VBLANKs begun */

	/* the sound latch's writes, for the host (the sound board): the value and the 68000's cycle */
	void (*sound_latch)(uint8_t value, uint64_t cycle);
} gb_board;

extern gb_board gb;

/* The work RAM: its two pieces one after the other (FEC000-FF3FFF at 0, FF8000-FFFFFF at 0x8000) and stored the other
   way round, as the Cave runtime's (Cave68kSDK, cave/machine.h): the host's place of the 'size' bytes from 'address'
   holds the big-endian value there as a little-endian one, so that the decompiled C reads and writes the work RAM's
   variables and structures in place (game/support.h: RAM16(address), ram(address, size)) */
static inline uint32_t gb_work_ram_offset(uint32_t address)
{
	address &= 0xFFFFFFu;
	return address >= 0xFF8000u ? 0x8000u + (address - 0xFF8000u) : address - 0xFEC000u;
}

static inline int gb_is_work_ram(uint32_t address)
{
	address &= 0xFFFFFFu;
	return (address >= 0xFEC000u && address < 0xFF4000u) || address >= 0xFF8000u;
}

static inline void *gb_work_ram_at(uint32_t address, uint32_t size)
{
	return &gb.ram[sizeof(gb.ram) - size - gb_work_ram_offset(address)];
}

void gb_board_init(const uint8_t *program);    /* power-on: the memories cleared, the 146's RAM 0xFFFF */
void gb_board_reset(void);

uint16_t gb_read16(uint32_t address, uint16_t mem_mask);
void gb_write16(uint32_t address, uint16_t data, uint16_t mem_mask);

/* The cycle (since power-on) at which the 68000 reaches VBLANK number 'k' (k >= 1): MAME's scheduler runs the CPU to
   the timer's time, floor(k * frame / cycle) cycles (as its divu_64x32 with divshift works it out) */
uint64_t gb_vblank_cycle(uint64_t k);
/* A VBLANK begins (at gb_vblank_cycle(gb.frame + 1)): the VBLANK bit's end set, the IRQ 6 line raised */
void gb_vblank_begin(void);

/* The board's state, FNV-1a over 32-bit big-endian words of the 68000's view of: FEC000-FF3FFF, FF8000-FFFFFF,
   200000-20FFFF, 340000-3407FF, 360000-3607FF, 380000-381FFF (what tools/mame/trace.lua hashes in MAME) */
uint32_t gb_state_hash(void);
/* Same hash with the 68000 stack region (FFBC00-FFBFFF; SSP = FFC000, no game variables live there) zeroed, for
   comparing the decompiled C (whose stack is native) against gref */
#define GB_STACK_BOTTOM 0xFFBC00u
#define GB_STACK_TOP    0xFFC000u
uint32_t gb_state_hash_no_stack(void);
/* the same places' bytes, in that order (GB_STATE_SIZE bytes) */
#define GB_STATE_SIZE (0x8000u + 0x8000u + 0x10000u + 0x800u + 0x800u + 0x2000u)
void gb_state_bytes(uint8_t *out);

#ifdef __cplusplus
}
#endif

#endif
