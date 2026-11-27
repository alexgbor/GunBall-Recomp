/*
    Name:        state.c
    Description: deterministic save states for Gun Ball (gunball/state.h)
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
*/
#include "gunball/state.h"

#include "gunball/board.h"
#include "gunball/program.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GB_STATE_MAGIC   0x54534247u /* "GBST" */
#define GB_STATE_VERSION 1u

typedef struct {
	uint32_t magic;
	uint32_t version;
	uint32_t program_crc;
	uint32_t accuracy;
	uint32_t sound_size;
	uint32_t event_count;
	uint64_t frame;
	uint16_t dsw;
	uint16_t reserved[3];
} gb_state_header;

void gb_input_log_init(gb_input_log *log)
{
	memset(log, 0, sizeof(*log));
	log->dsw = GB_DSW_DEFAULT;
	log->last_inputs = GB_INPUTS_IDLE;
	log->last_system = GB_SYSTEM_IDLE;
	log->last_dsw3 = GB_DSW3_IDLE;
}

void gb_input_log_free(gb_input_log *log)
{
	free(log->events);
	memset(log, 0, sizeof(*log));
}

void gb_input_log_reset(gb_input_log *log, uint16_t dsw)
{
	log->dsw = dsw;
	log->last_inputs = GB_INPUTS_IDLE;
	log->last_system = GB_SYSTEM_IDLE;
	log->last_dsw3 = GB_DSW3_IDLE;
	log->count = 0;
}

static void push_event(gb_input_log *log, uint32_t frame, uint16_t port, uint16_t value)
{
	if (log->count == log->capacity)
	{
		const size_t ncap = log->capacity ? log->capacity * 2u : 256u;
		gb_input_event *ne = (gb_input_event *)realloc(log->events, ncap * sizeof(*ne));
		if (!ne) return;
		log->events = ne;
		log->capacity = ncap;
	}
	log->events[log->count++] = (gb_input_event){ frame, port, value };
}

void gb_input_log_record(gb_input_log *log, uint64_t frame, uint16_t inputs, uint16_t system, uint16_t dsw3)
{
	const uint32_t f32 = (uint32_t)frame;
	const uint16_t sys_masked = (uint16_t)(system & 0xfff7u);
	if (inputs != log->last_inputs)
	{
		push_event(log, f32, GB_PORT_INPUTS, inputs);
		log->last_inputs = inputs;
	}
	if (sys_masked != (log->last_system & 0xfff7u))
	{
		push_event(log, f32, GB_PORT_SYSTEM, sys_masked);
		log->last_system = sys_masked;
	}
	if (dsw3 != log->last_dsw3)
	{
		push_event(log, f32, GB_PORT_DSW3, dsw3);
		log->last_dsw3 = dsw3;
	}
}

const char *gb_state_save(const char *path, const gb_input_log *log, const gb_sound *sound,
	uint64_t frame, uint32_t accuracy, uint32_t program_crc)
{
	FILE *f = fopen(path, "wb");
	if (!f)
		return "cannot create state file";

	gb_state_header hdr;
	memset(&hdr, 0, sizeof(hdr));
	hdr.magic = GB_STATE_MAGIC;
	hdr.version = GB_STATE_VERSION;
	hdr.program_crc = program_crc;
	hdr.accuracy = accuracy;
	hdr.sound_size = (uint32_t)sizeof(gb_sound);
	hdr.event_count = (uint32_t)log->count;
	hdr.frame = frame;
	hdr.dsw = log->dsw;

	/* Zero out host pointers in a copy of gb_sound before writing to disk */
	gb_sound s_copy = *sound;
	s_copy.rom = NULL;
	s_copy.cpu.ctx = NULL;
	s_copy.cpu.read8 = NULL;
	s_copy.cpu.write8 = NULL;
	memset(&s_copy.ym.intf, 0, sizeof(s_copy.ym.intf));
	s_copy.oki[0].rom = NULL;
	s_copy.oki[1].rom = NULL;
	s_copy.hook_ctx = NULL;
	s_copy.on_sample = NULL;
	s_copy.on_ym_write = NULL;
	s_copy.on_oki_write = NULL;

	int ok = fwrite(&hdr, sizeof(hdr), 1, f) == 1
		&& fwrite(&s_copy, sizeof(s_copy), 1, f) == 1
		&& (log->count == 0 || fwrite(log->events, sizeof(gb_input_event), log->count, f) == log->count);
	fclose(f);
	return ok ? NULL : "failed writing state file";
}

const char *gb_state_load(const char *path, gb_input_log *log, gb_sound *sound,
	uint64_t *out_frame, uint32_t *out_accuracy, uint32_t program_crc)
{
	FILE *f = fopen(path, "rb");
	if (!f)
		return "state file not found";

	gb_state_header hdr;
	if (fread(&hdr, sizeof(hdr), 1, f) != 1)
	{
		fclose(f);
		return "truncated state header";
	}
	if (hdr.magic != GB_STATE_MAGIC || hdr.version != GB_STATE_VERSION)
	{
		fclose(f);
		return "unsupported state file format";
	}
	if (hdr.program_crc != program_crc)
	{
		fclose(f);
		return "state is for a different ROM set";
	}
	if (hdr.sound_size != (uint32_t)sizeof(gb_sound))
	{
		fclose(f);
		return "state is from an incompatible build";
	}

	gb_sound s_loaded;
	if (fread(&s_loaded, sizeof(s_loaded), 1, f) != 1)
	{
		fclose(f);
		return "truncated sound state";
	}

	gb_input_event *events = NULL;
	if (hdr.event_count > 0)
	{
		events = (gb_input_event *)malloc((size_t)hdr.event_count * sizeof(*events));
		if (!events || fread(events, sizeof(*events), hdr.event_count, f) != hdr.event_count)
		{
			free(events);
			fclose(f);
			return "truncated input log in state";
		}
	}
	fclose(f);

	/* Fast-forward the 68000 headlessly (without running audio or video) to hdr.frame */
	void (*saved_latch)(uint8_t, uint64_t) = gb.sound_latch;
	void (*saved_irq)(uint32_t, uint64_t) = gb_program_on_irq;
	gb.sound_latch = NULL;
	gb_program_on_irq = NULL;

	gb_program_reset();
	gb.dsw = hdr.dsw;
	gb.inputs = GB_INPUTS_IDLE;
	gb.system = GB_SYSTEM_IDLE;
	gb.dsw3 = GB_DSW3_IDLE;

	size_t next = 0;
	for (uint64_t fr = 0; fr < hdr.frame; fr++)
	{
		while (next < hdr.event_count && events[next].frame <= fr)
		{
			if (events[next].port == GB_PORT_INPUTS)      gb.inputs = events[next].value;
			else if (events[next].port == GB_PORT_SYSTEM) gb.system = events[next].value;
			else if (events[next].port == GB_PORT_DSW3)   gb.dsw3 = events[next].value;
			next++;
		}
		gb_program_run_frame();
	}

	/* Restore live pointers into the loaded sound snapshot */
	const uint8_t *s_rom = sound->rom;
	void *cpu_ctx = sound->cpu.ctx;
	uint8_t (*cpu_r)(void *, uint32_t) = sound->cpu.read8;
	void (*cpu_w)(void *, uint32_t, uint8_t) = sound->cpu.write8;
	const gb_ym2151_intf ym_intf = sound->ym.intf;
	const uint8_t *oki0_rom = sound->oki[0].rom;
	const uint8_t *oki1_rom = sound->oki[1].rom;
	void *hook_ctx = sound->hook_ctx;
	void (*on_sample)(void *, int16_t, int16_t) = sound->on_sample;
	void (*on_ym)(void *, uint64_t, uint8_t, uint8_t) = sound->on_ym_write;
	void (*on_oki)(void *, uint64_t, int, uint8_t) = sound->on_oki_write;

	*sound = s_loaded;
	sound->rom = s_rom;
	sound->cpu.ctx = cpu_ctx;
	sound->cpu.read8 = cpu_r;
	sound->cpu.write8 = cpu_w;
	sound->ym.intf = ym_intf;
	sound->oki[0].rom = oki0_rom;
	sound->oki[1].rom = oki1_rom;
	sound->hook_ctx = hook_ctx;
	sound->on_sample = on_sample;
	sound->on_ym_write = on_ym;
	sound->on_oki_write = on_oki;

	gb.sound_latch = saved_latch;
	gb_program_on_irq = saved_irq;

	/* Replace input log so further gameplay can be saved again seamlessly */
	free(log->events);
	log->events = events;
	log->count = hdr.event_count;
	log->capacity = hdr.event_count;
	log->dsw = hdr.dsw;
	log->last_inputs = gb.inputs;
	log->last_system = (uint16_t)(gb.system & 0xfff7u);
	log->last_dsw3 = gb.dsw3;

	if (out_frame) *out_frame = hdr.frame;
	if (out_accuracy) *out_accuracy = hdr.accuracy;
	return NULL;
}
