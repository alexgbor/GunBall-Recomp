/*
    Name:        state.h
    Description: deterministic save states for Gun Ball: stores the board's DIP switches, input event log from
                 power-on to the saved frame, and an exact snapshot of the sound board (HuC6280, YM2151, OKI1/2).
                 Loading replays the 68000 headlessly at full speed (without video/audio) to the exact frame and
                 restores the sound board snapshot, matching an uninterrupted run frame-for-frame and sample-for-sample.
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
*/
#ifndef GUNBALL_STATE_H
#define GUNBALL_STATE_H

#include "gunball/sound.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
	GB_PORT_INPUTS = 0,
	GB_PORT_SYSTEM = 1,
	GB_PORT_DSW3   = 2
};

typedef struct gb_input_event {
	uint32_t frame;
	uint16_t port;
	uint16_t value;
} gb_input_event;

typedef struct gb_input_log {
	uint16_t dsw;
	uint16_t last_inputs;
	uint16_t last_system;
	uint16_t last_dsw3;
	gb_input_event *events;
	size_t count;
	size_t capacity;
} gb_input_log;

void gb_input_log_init(gb_input_log *log);
void gb_input_log_free(gb_input_log *log);
void gb_input_log_reset(gb_input_log *log, uint16_t dsw);
void gb_input_log_record(gb_input_log *log, uint64_t frame, uint16_t inputs, uint16_t system, uint16_t dsw3);

/* Saves a state file at 'path' after 'frame' completed frames. Returns NULL on success or an error string. */
const char *gb_state_save(const char *path, const gb_input_log *log, const gb_sound *sound,
	uint64_t frame, uint32_t accuracy, uint32_t program_crc);

/* Loads a state file from 'path', replays the 68000 headlessly to the saved frame, restores 'sound' and 'log',
   and outputs the restored frame and accuracy mode. Returns NULL on success or an error string. */
const char *gb_state_load(const char *path, gb_input_log *log, gb_sound *sound,
	uint64_t *out_frame, uint32_t *out_accuracy, uint32_t program_crc);

#ifdef __cplusplus
}
#endif

#endif
