/**
 *    Name:        program.h
 *    Description: Gun Ball's decompiled 68000 program as a port runs it, a frame at a time
 *    Version:     0.1.0
 *    Created:     27-11-2026
 *
 *    license:BSD-3-Clause
 *    After Cave68kSDK's include/cave/program.h (BSD-3-Clause: runtime/LICENSE.cave68k, runtime/LICENSE.tmnt-runtime).
 *    The program runs on a stack of its own (host/tasks.h). program_run_frame runs it until the next VBLANK
 *    (gb_vblank_cycle(gb.frame + 1)); when it returns, the board holds the state right before VBLANK begins
 *    (matching gref.cpp and MAME's frame notifier). Inputs applied by the host before the next program_run_frame
 *    take effect as VBLANK begins and IRQ 6 is raised.
 */
#ifndef GUNBALL_PROGRAM_H
#define GUNBALL_PROGRAM_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Initialize the board, load the program's ROM tables, and create the game task.
   'program' must point to the 1 MB big-endian 68000 program ROM and stay valid for the lifetime of the run.
   Returns NULL on success, or an error message. */
const char *gb_program_start(const uint8_t *program);

/* Run the program to the next VBLANK (state ready before VBLANK begins and IRQ 6 is raised). */
void gb_program_run_frame(void);

/* Reset the board and restart the program from its reset vector on the next frame. */
void gb_program_reset(void);

/* Optional hook invoked whenever IRQ 6 is taken: (irq_index, vector_fetch_cycle). */
extern void (*gb_program_on_irq)(uint32_t index, uint64_t cycle);

/* Arcade slowdown (TIMING_MODEL): on by default (exact MAME timing). */
void gb_program_set_slowdown(bool on);
bool gb_program_slowdown(void);
bool gb_program_timed(void);
uint64_t gb_program_slow_frames(void);
uint64_t gb_program_frame_cycles(void);
bool gb_program_frame_lagged(void);
uint64_t gb_program_frames(void);
uint32_t gb_program_interrupts(void);
uint64_t gb_program_cycles(void);

#ifdef __cplusplus
}
#endif

#endif
