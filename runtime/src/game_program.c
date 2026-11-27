/**
 *    Name:        game_program.c
 *    Description: Gun Ball's decompiled 68000 program runtime: ROM data and table loading, status register,
 *                 VBLANK and IRQ 6 timing (with MAME's 68000 E-clock autovector sync), and frame stepping
 *    Version:     0.1.0
 *    Created:     27-11-2026
 *
 *    license:BSD-3-Clause
 *    After Cave68kSDK's src/game_program.c and tmntarcade-decomp's runtime/src/game_program.c
 *    (BSD-3-Clause: runtime/LICENSE.cave68k, runtime/LICENSE.tmnt-runtime), adapted to Gun Ball's board
 *    (gunball/board.h: exact 58 Hz attosecond VBLANK cycles, IRQ 6 with MAME's vpa_sync/vpa_after E-clock wait).
 */
#include "game/support.h"

#include "gunball/board.h"
#include "gunball/program.h"
#include "host/tasks.h"

#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SR_MASK         0xA700u    /* system byte: trace, supervisor, interrupt mask */
#define SR_S            0x2000u
#define RESET_CYCLES    34u        /* MAME m68000 state_reset_dp(): 34 cycles before first instruction */
#define WAIT_ROUND_MOST 64u        /* more than one 00022A wait-loop round (22 cycles), less than any frame's work */
#define MAX_DEPTH       16
#define MAX_TABLE       0x40000u   /* max bytes copied for a ROM table (256 KB) */

static uint32_t status = 0x2700u;
static uint32_t saved[MAX_DEPTH];
static size_t depth;
static uint32_t interrupts;
static host_task *port_task, *game_task;
static jmp_buf restart;
static bool reset_pending;
static bool started;

/* Board time in 68000 cycles (game/support.h) */
uint64_t m68k_time = RESET_CYCLES;
uint64_t m68k_event_at;
static uint64_t m68k_vblank_at;
uint32_t m68k_extra;
static uint64_t last_vpa_time;     /* MAME m68000_device::m_last_vpa_time (E-clock VPA sync) */

static bool slowdown = true;
static bool timed = true;
static uint64_t slow_frames;
static bool lagged;
static uint64_t time_at_wait = RESET_CYCLES;
static uint64_t last_frame_cycles;
static bool waiting;
static uint64_t work_began = RESET_CYCLES;
static uint64_t handled_at = RESET_CYCLES;

void (*gb_program_on_irq)(uint32_t index, uint64_t cycle);

/* ---- stopping, with where ---- */

static GAME_NORETURN void stopped(const char *what, uint32_t address)
{
	fprintf(stderr, "68000 stopped: %s %06X (frame %llu, cycle %llu)\n", what, (unsigned)address & 0xFFFFFFu,
		(unsigned long long)gb.frame, (unsigned long long)m68k_time);
	exit(3);
}

void invalid_jump(uint32_t address)
{
	stopped("a jump no case of its switch has, to", address);
}

void lost_stack(uint32_t address)
{
	stopped("the code keeps a stack the C does not have, at", address);
}

FILE *game_trace_file;

void game_trace(uint32_t address)
{
	if (game_trace_file)
		fprintf(game_trace_file, "%06X\n", (unsigned)address & 0xFFFFFFu);
}

void game_trace_block(uint32_t address)
{
	if (game_trace_file)
		fprintf(game_trace_file, "%06X\n", (unsigned)address & 0xFFFFFFu);
}

/* ---- the program's data: program ROM or work RAM ---- */

const uint8_t *data_at(uint32_t address)
{
	address &= 0xFFFFFFu;
	if (address < GB_PROGRAM_SIZE)
		return &gb.program[address];
	if (gb_is_work_ram(address))
		return (const uint8_t *)gb_work_ram_at(address, 1u);
	stopped("the program read data where it has none, at", address);
}

#define RECORD_COPIES 32
#define RECORD_MAX    64u

const void *data_record(uint32_t address, uint32_t size)
{
	static uint8_t copies[RECORD_COPIES][RECORD_MAX];
	static unsigned next;
	uint8_t *copy;

	address &= 0xFFFFFFu;
	if (size > 0 && gb_is_work_ram(address) && gb_is_work_ram(address + size - 1u))
		return gb_work_ram_at(address, size);
	if (size > RECORD_MAX || address + size > GB_PROGRAM_SIZE)
		stopped("the program read a record it cannot have at", address);
	copy = copies[next++ % RECORD_COPIES];
	for (uint32_t at = 0; at < size; at++)
		copy[size - 1u - at] = gb.program[address + at];
	return copy;
}

/* Load every table of src/table.c in the host's byte order */
static const char *load_tables(void)
{
	static char problem[160];

	for (size_t index = 0; index < game_table_count; index++)
	{
		const game_table *table = &game_tables[index];
		const uint32_t addr = table->address & 0xFFFFFFu;
		uint32_t length;
		uint8_t *copy;

		if (addr >= GB_PROGRAM_SIZE)
		{
			snprintf(problem, sizeof(problem), "the program's table %s is outside its ROM", table->name);
			return problem;
		}
		length = GB_PROGRAM_SIZE - addr;
		if (length > MAX_TABLE)
			length = MAX_TABLE;
		copy = calloc(1, length + 4u);
		if (!copy)
			return "no memory for the program's tables";
		memcpy(copy, gb.program + addr, length);
		if (table->element > 1)
			for (uint32_t first = 0; first + table->element <= length; first += table->element)
				for (uint32_t low = first, high = first + table->element - 1u; low < high; low++, high--)
				{
					const uint8_t byte = copy[low];
					copy[low] = copy[high];
					copy[high] = byte;
				}
		*table->data = copy;
	}
	return NULL;
}

/* ---- vector handlers by address ---- */

static void (*code_at(uint32_t address))(void)
{
	size_t low = 0, high = game_code_count;

	address &= 0xFFFFFFu;
	while (low < high)
	{
		const size_t middle = (low + high) / 2;
		if (game_code[middle].address < address)
			low = middle + 1;
		else
			high = middle;
	}
	if (low < game_code_count && game_code[low].address == address)
		return game_code[low].function;
	stopped("no code of the program starts at", address);
}

/* ---- status register and IRQ 6 ---- */

uint16_t status_system(void)
{
	return (uint16_t)status;
}

void write_status(uint32_t value)
{
	status = value & SR_MASK;
}

void return_from_exception(void)
{
	if (depth)
		status = saved[depth - 1];
}

void take_interrupts(void)
{
	for (;;)
	{
		const int level = gb.irq6 ? 6 : 0;
		void (*handler)(void);

		if (level == 0 || (uint32_t)level <= ((status >> 8) & 7u))
			return;
		if (depth == MAX_DEPTH)
			stopped("too many interrupts nest", 0);
		handler = code_at(data32(4u * (24u + (uint32_t)level)));
		saved[depth++] = status;
		status = (status & ~0x8700u) | SR_S | ((uint32_t)level << 8);
		if (timed)
		{
			/* MAME m68000_device state_interrupt_dp(): 10 cycles to CPU-space IACK read, then vpa_sync() +
			   vpa_after(1) E-clock wait, 16 more cycles to vector read (total 26 + vpa_wait), and 18 more
			   to first handler instruction (total 44 + vpa_wait). */
			const uint64_t ack_at = m68k_time + 10u;
			uint64_t sync;
			if (last_vpa_time >= ack_at)
				sync = last_vpa_time;
			else
			{
				const uint64_t mod = ack_at % 10u;
				sync = (mod < 7u) ? (ack_at - mod + 10u) : (ack_at - mod + 20u);
				last_vpa_time = sync;
			}
			const uint64_t vpa_wait = (sync - ack_at) + 1u;
			if (gb_program_on_irq)
				gb_program_on_irq(interrupts, m68k_time + 26u + vpa_wait);
			m68k_time += 44u + vpa_wait;
		}
		interrupts++;
		handler();
		depth--;
		status = saved[depth];
		if (level == 6 && depth == 0)
			handled_at = m68k_time;
	}
}

/* ---- frames ---- */

static void next_frame(void)
{
	/* Yield to the port right BEFORE VBLANK begins (matching gref.cpp and MAME's frame notifier):
	   the port inspects the frame state and applies the next frame's inputs, then resumes us. */
	host_task_switch(port_task);
	if (reset_pending)
	{
		reset_pending = false;
		longjmp(restart, 1);
	}
	/* Now VBLANK begins: advance frame counter, set 529 us VBLANK window, and assert IRQ 6. */
	gb_vblank_begin();
	m68k_vblank_at = gb_vblank_cycle(gb.frame + 1u);
	m68k_event_at = m68k_vblank_at;
}

static void vblank_came(void)
{
	if (!slowdown)
	{
		m68k_vblank_at = gb_vblank_cycle(gb.frame + 2u);
		m68k_event_at = m68k_vblank_at;
		return;
	}
	const bool was_waiting = waiting;
	lagged = !was_waiting;
	if (was_waiting)
		work_began = m68k_time;
	else
		slow_frames++;
	waiting = false;
	next_frame();
}

void m68k_event_came(uint64_t at)
{
	timed = true;
	while (m68k_vblank_at <= at)
		vblank_came();
	take_interrupts();
}

void frame_wait(void)
{
	if (m68k_time != time_at_wait)
		timed = true;
	if (slowdown && timed)
	{
		if (m68k_time - handled_at < WAIT_ROUND_MOST)
			return;
		if (!waiting)
			last_frame_cycles = m68k_time - work_began;
		waiting = true;
		time_at_wait = m68k_time;
		return;
	}
	lagged = false;
	last_frame_cycles = m68k_time - time_at_wait;
	m68k_time = m68k_vblank_at;
	time_at_wait = m68k_time;
	next_frame();
}

void stop(uint32_t value)
{
	write_status(value);
	while (!gb.irq6 || 6u <= ((status >> 8) & 7u))
	{
		m68k_time = m68k_vblank_at;
		next_frame();
	}
	take_interrupts();
}

void reset_devices(void)
{
}

static uint64_t cycles_now(void)
{
	/* The program polls VBLANK via "move.w $ff404c.l, D0" (0001FE): MAME's 68000 fetches the two abs.l extension
	   words (8 cycles) before issuing the bus read, so the port sees the cycle 8 clocks after instruction start. */
	return (m68k_time - m68k_extra) + 8u;
}

static void reset_state(void)
{
	gb_board_reset();
	status = 0x2700u;
	depth = 0;
	interrupts = 0;
	last_vpa_time = 0;
	m68k_time = time_at_wait = work_began = handled_at = RESET_CYCLES;
	m68k_extra = 0;
	m68k_vblank_at = gb_vblank_cycle(1u);
	m68k_event_at = m68k_vblank_at;
	slow_frames = 0;
	waiting = false;
	lagged = false;
}

static void run_program(void)
{
	started = true;
	if (setjmp(restart))
		reset_state();
	game_entry();
	stopped("the program came to its end, after", 0);
}

const char *gb_program_start(const uint8_t *program)
{
	const char *problem;

	gb.now = cycles_now;
	gb_board_init(program);
	if ((problem = load_tables()) != NULL)
		return problem;
	reset_state();
	port_task = host_task_main();
	game_task = host_task_create(run_program);
	return NULL;
}

void gb_program_reset(void)
{
	if (started)
		reset_pending = true;
}

void gb_program_run_frame(void)
{
	host_task_switch(game_task);
}

void gb_program_set_slowdown(bool on) { slowdown = on; }
bool gb_program_slowdown(void) { return slowdown; }
bool gb_program_timed(void) { return timed; }
uint64_t gb_program_slow_frames(void) { return slow_frames; }
uint64_t gb_program_frame_cycles(void) { return last_frame_cycles; }
bool gb_program_frame_lagged(void) { return lagged; }
uint64_t gb_program_frames(void) { return gb.frame; }
uint32_t gb_program_interrupts(void) { return interrupts; }
uint64_t gb_program_cycles(void) { return m68k_time; }
