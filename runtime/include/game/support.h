/**
 *    Name:        support.h
 *    Description: what Gun Ball's decompiled 68000 program (src/) uses besides its own C: the work RAM, the
 *                 program's data, the board's devices on the bus, the frame and the interrupts, and the 68000's
 *                 arithmetic where the IR does not spell it out
 *    Version:     0.1.0
 *    Created:     27-11-2026
 *
 *    license:BSD-3-Clause
 *    After Cave68kSDK's include/game/support.h and tmntarcade-decomp's runtime/include/game/support.h
 *    (BSD-3-Clause: runtime/LICENSE.cave68k, runtime/LICENSE.tmnt-runtime), adapted to Gun Ball's board
 *    (gunball/board.h: split work RAM FEC000-FF3FFF and FF8000-FFFFFF around the DECO 146, playfield/sprite/palette
 *    regions, MAME's 58 Hz VBLANK timing).
 */
#ifndef GAME_SUPPORT_H
#define GAME_SUPPORT_H

#include "m68000/ops.h"
#include "gunball/board.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Functions that stop the game: the C compiler knows they do not come back */
#if defined(_MSC_VER)
#define GAME_NORETURN __declspec(noreturn)
#else
#define GAME_NORETURN _Noreturn
#endif

#define BOARD_ORIGINAL(name) original_##name

#ifdef GAME_CONSOLE
#define CONSOLE_ORIGINAL(name) original_##name
#else
#define CONSOLE_ORIGINAL(name) name
#endif

/* ---- the work RAM (FEC000-FF3FFF and FF8000-FFFFFF, reversed in gb.ram) ---- */

#define WORK_RAM 0xFEC000u

#define RAM8(address)   (*(uint8_t *)gb_work_ram_at((address), 1u))
#define RAM16(address)  (*(uint16_t *)gb_work_ram_at((address), 2u))
#define RAM32(address)  (*(uint32_t *)gb_work_ram_at((address), 4u))
#define RAM8S(address)  (*(int8_t *)gb_work_ram_at((address), 1u))
#define RAM16S(address) (*(int16_t *)gb_work_ram_at((address), 2u))
#define RAM32S(address) (*(int32_t *)gb_work_ram_at((address), 4u))

/* A part of a variable, or a variable read with another width: 'offset' bytes from the host's start of it */
#define AS8(variable)  (*(uint8_t *)&(variable))
#define AS16(variable) (*(uint16_t *)&(variable))
#define AS32(variable) (*(uint32_t *)&(variable))
#define AT8(variable, offset)  (*(uint8_t *)((uint8_t *)&(variable) + (offset)))
#define AT16(variable, offset) (*(uint16_t *)((uint8_t *)&(variable) + (offset)))
#define AT32(variable, offset) (*(uint32_t *)((uint8_t *)&(variable) + (offset)))

/* A structure of the game's in work RAM at 'address', 'size' bytes */
#define ram(address, size) gb_work_ram_at((address), (size))

/* ---- the program's data ---- */

const uint8_t *data_at(uint32_t address);

static inline uint32_t data8(uint32_t address)
{
	return *data_at(address);
}

static inline uint32_t data16(uint32_t address)
{
	return (uint32_t)*data_at(address) << 8 | *data_at(address + 1u);
}

static inline uint32_t data32(uint32_t address)
{
	return data16(address) << 16 | data16(address + 2u);
}

const void *data_record(uint32_t address, uint32_t size);

#define DATA8(address)   data8(address)
#define DATA16(address)  data16(address)
#define DATA32(address)  data32(address)
#define DATA8S(address)  ((int8_t)data8(address))
#define DATA16S(address) ((int16_t)data16(address))
#define DATA32S(address) ((int32_t)data32(address))

/* A table the C reads by name (the decompiler's registry, src/table.c) */
typedef struct
{
	const char *name;
	uint32_t address;
	const void **data;
	uint32_t element;
} game_table;

extern const game_table game_tables[];
extern const size_t game_table_count;

/* A table read with another width than its elements': 'offset' bytes into it, as the program has it */
#define TABLE8(table, offset)  DATA8(table##_ADDRESS + (offset))
#define TABLE16(table, offset) DATA16(table##_ADDRESS + (offset))
#define TABLE32(table, offset) DATA32(table##_ADDRESS + (offset))

#define LINKED(base, link) (((base) & 0xFFFF0000u) | (link))
#define IN_PAGE(base, low) (((base) & ~0xFFu) | (low))

/* ---- the board's memories (tools/game_profile.py REGIONS) ---- */

#define PALETTE_RAM   0x380000u
#define SPRITE_RAM_1  0x340000u
#define SPRITE_RAM_2  0x360000u
#define PLAYFIELD_RAM 0x200000u

/* A register of a device of the board, by its name: the bus hands it the read or the write */
#define io_read8(address)          mem_read8(address)
#define io_read16(address)         mem_read16(address)
#define io_read32(address)         mem_read32(address)
#define io_write8(address, data)   mem_write8((address), (uint8_t)(data))
#define io_write16(address, data)  mem_write16((address), (uint16_t)(data))
#define io_write32(address, data)  mem_write32((address), (uint32_t)(data))

/* ---- the frame, the status register and the interrupts ---- */

void frame_wait(void);
void take_interrupts(void);

extern uint64_t m68k_time, m68k_event_at;
extern uint32_t m68k_extra;
void m68k_event_came(uint64_t at);

static inline void m68k_cycles(uint32_t cycles)
{
	m68k_time += cycles;
	m68k_extra += cycles;
}

static inline void m68k_block(uint32_t cycles, uint32_t point)
{
	const uint64_t start = m68k_time - m68k_extra;

	m68k_time += cycles;
	m68k_extra = 0;
	if (start + point >= m68k_event_at)
		m68k_event_came(start + point);
}

static inline void m68k_branch(uint32_t cycles, uint32_t point, uint32_t other_way)
{
	const uint32_t extra = m68k_extra;
	const uint64_t start = m68k_time - extra;

	m68k_time += cycles;
	m68k_extra = 0;
	if (start + (extra ? other_way + extra : point) >= m68k_event_at)
		m68k_event_came(start + (extra ? other_way + extra : point));
}

void write_status(uint32_t value);
uint16_t status_system(void);
void return_from_exception(void);
void stop(uint32_t value);
void reset_devices(void);

/* The code the board runs by address: the handlers of the vectors (src/table.c) */
typedef struct
{
	uint32_t address;
	void (*function)(void);
} game_code_entry;

extern const game_code_entry game_code[];      /* sorted by address */
extern const size_t game_code_count;
void game_entry(void);                          /* the code at the reset vector */

extern uint32_t *const game_context[];
extern const size_t game_context_count;

GAME_NORETURN void invalid_jump(uint32_t address);
GAME_NORETURN void lost_stack(uint32_t address);

extern FILE *game_trace_file;
void game_trace(uint32_t address);
void game_trace_block(uint32_t address);

#ifdef __cplusplus
}
#endif

#ifndef unreachable
#if defined(_MSC_VER)
#define unreachable() __assume(0)
#else
#define unreachable() __builtin_unreachable()
#endif
#endif

#endif
