/**
 *    Name:        main.c
 *    Description: gb_headless: runs Gun Ball's decompiled 68000 program (src/) against the board model (runtime/)
 *                 with the same CLI and trace outputs as tools/reference/gref.cpp, for frame-by-frame verification
 *                 against gref and MAME 0.289 (tools/mame_trace.py --against build/bin/gb_headless)
 *    Version:     0.1.0
 *    Created:     27-11-2026
 *
 *    license:BSD-3-Clause
 */
#include "gunball/board.h"
#include "gunball/inflate.h"
#include "gunball/program.h"
#include "gunball/regions.h"
#include "gunball/sound.h"
#include "gunball/state.h"
#include "gunball/video.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct
{
	int frame;
	char port[32];
	uint32_t value;
} input_change;

static FILE *g_irqs;
static FILE *g_latch;
static FILE *g_ym_writes;
static FILE *g_oki_writes;
static FILE *g_wav;
static uint32_t g_wav_frames;
static gb_sound *g_sound;

static void on_irq(uint32_t index, uint64_t cycle)
{
	if (g_irqs)
		fprintf(g_irqs, "%u %llu 000000\n", (unsigned)index, (unsigned long long)cycle);
}

static void on_sound_latch(uint8_t value, uint64_t cycle)
{
	if (g_latch)
		fprintf(g_latch, "%llu %02x\n", (unsigned long long)cycle, (unsigned)value);
	if (g_sound)
		gb_sound_latch_68k(g_sound, value, cycle);
}

static void on_sound_sample(void *ctx, int16_t left, int16_t right)
{
	(void)ctx;
	if (g_wav)
	{
		const uint8_t b[4] = { (uint8_t)left, (uint8_t)(left >> 8), (uint8_t)right, (uint8_t)(right >> 8) };
		fwrite(b, 1, 4, g_wav);
		g_wav_frames++;
	}
}

static void on_ym_write(void *ctx, uint64_t cycle, uint8_t offset, uint8_t data)
{
	(void)ctx;
	if (g_ym_writes)
		fprintf(g_ym_writes, "%llu %u %02x\n", (unsigned long long)cycle, (unsigned)offset, (unsigned)data);
}

static void on_oki_write(void *ctx, uint64_t cycle, int chip, uint8_t data)
{
	(void)ctx;
	if (g_oki_writes)
		fprintf(g_oki_writes, "%llu %d %02x\n", (unsigned long long)cycle, chip, (unsigned)data);
}

static void write_wav_header(FILE *f, uint32_t sample_frames, uint32_t sample_rate)
{
	const uint32_t data_bytes = sample_frames * 4u;
	const uint32_t riff_size = data_bytes + 36u;
	const uint32_t byte_rate = sample_rate * 4u;
	uint8_t h[44] = {
		'R','I','F','F', (uint8_t)riff_size, (uint8_t)(riff_size>>8), (uint8_t)(riff_size>>16), (uint8_t)(riff_size>>24),
		'W','A','V','E', 'f','m','t',' ', 16,0,0,0, 1,0, 2,0,
		(uint8_t)sample_rate, (uint8_t)(sample_rate>>8), (uint8_t)(sample_rate>>16), (uint8_t)(sample_rate>>24),
		(uint8_t)byte_rate, (uint8_t)(byte_rate>>8), (uint8_t)(byte_rate>>16), (uint8_t)(byte_rate>>24),
		4,0, 16,0, 'd','a','t','a',
		(uint8_t)data_bytes, (uint8_t)(data_bytes>>8), (uint8_t)(data_bytes>>16), (uint8_t)(data_bytes>>24)
	};
	fseek(f, 0, SEEK_SET);
	fwrite(h, 1, sizeof(h), f);
}

static input_change *load_inputs(const char *path, size_t *out_count)
{
	FILE *f = fopen(path, "r");
	input_change *list = NULL;
	size_t count = 0, cap = 0;
	char line[256];

	if (!f)
	{
		fprintf(stderr, "gb_headless: cannot read %s\n", path);
		exit(1);
	}
	while (fgets(line, sizeof(line), f))
	{
		int frame;
		char port[32];
		unsigned value;
		if (line[0] == '\0' || line[0] == '#' || line[0] == '\n' || line[0] == '\r')
			continue;
		if (sscanf(line, "%d %31s %x", &frame, port, &value) == 3)
		{
			if (count == cap)
			{
				cap = cap ? cap * 2 : 64;
				list = realloc(list, cap * sizeof(*list));
			}
			list[count].frame = frame;
			strncpy(list[count].port, port, sizeof(list[count].port) - 1);
			list[count].port[sizeof(list[count].port) - 1] = '\0';
			list[count].value = value;
			count++;
		}
	}
	fclose(f);
	*out_count = count;
	return list;
}

static void apply(const input_change *c)
{
	if (strcmp(c->port, "INPUTS") == 0)
		gb.inputs = (uint16_t)c->value;
	else if (strcmp(c->port, "SYSTEM") == 0)
		gb.system = (uint16_t)(c->value & ~GB_SYSTEM_VBLANK);
	else if (strcmp(c->port, "DSW") == 0)
		gb.dsw = (uint16_t)c->value;
	else if (strcmp(c->port, "DSW3") == 0)
		gb.dsw3 = (uint16_t)c->value;
	else if (c->port[0] == 'm')
	{
		const uint32_t address = (uint32_t)strtoul(c->port + 1, NULL, 16);
		const uint16_t mask = (address & 1u) ? 0x00FFu : 0xFF00u;
		gb_write16(address & ~1u, (uint16_t)(c->value << ((address & 1u) ? 0 : 8)), mask);
	}
	else
		fprintf(stderr, "gb_headless: unknown port %s\n", c->port);
}

int main(int argc, char **argv)
{
	const char *regions_path = "build/gunball.regions";
	const char *hashes_path = NULL, *dumps_path = NULL, *dump_path = NULL;
	const char *irqs_path = NULL, *latch_path = NULL, *inputs_path = NULL, *pictures_path = NULL;
	const char *sound_hashes_path = NULL, *ym_writes_path = NULL, *oki_writes_path = NULL, *wav_path = NULL;
	const char *save_state_path = NULL, *load_state_path = NULL;
	int frames = 600, dump_frame = -1, dumps_from = 0, dumps_count = 1 << 30, pictures_every = 1, save_state_frame = -1;
	int accuracy_mode = GB_ACCURACY_MAME;
	bool no_stack = false;

	for (int i = 1; i < argc; i++)
	{
		const char *a = argv[i];
		if (strcmp(a, "--regions") == 0 && i + 1 < argc) regions_path = argv[++i];
		else if (strcmp(a, "--frames") == 0 && i + 1 < argc) frames = atoi(argv[++i]);
		else if (strcmp(a, "--hashes") == 0 && i + 1 < argc) hashes_path = argv[++i];
		else if (strcmp(a, "--dumps") == 0 && i + 1 < argc) dumps_path = argv[++i];
		else if (strcmp(a, "--dumps-from") == 0 && i + 1 < argc) dumps_from = atoi(argv[++i]);
		else if (strcmp(a, "--dumps-count") == 0 && i + 1 < argc) dumps_count = atoi(argv[++i]);
		else if (strcmp(a, "--dump") == 0 && i + 2 < argc) { dump_frame = atoi(argv[++i]); dump_path = argv[++i]; }
		else if (strcmp(a, "--irqs") == 0 && i + 1 < argc) irqs_path = argv[++i];
		else if (strcmp(a, "--latch") == 0 && i + 1 < argc) latch_path = argv[++i];
		else if (strcmp(a, "--inputs") == 0 && i + 1 < argc) inputs_path = argv[++i];
		else if (strcmp(a, "--pictures") == 0 && i + 1 < argc) pictures_path = argv[++i];
		else if (strcmp(a, "--pictures-every") == 0 && i + 1 < argc) pictures_every = atoi(argv[++i]);
		else if (strcmp(a, "--sound-hashes") == 0 && i + 1 < argc) sound_hashes_path = argv[++i];
		else if (strcmp(a, "--ym-writes") == 0 && i + 1 < argc) ym_writes_path = argv[++i];
		else if (strcmp(a, "--oki-writes") == 0 && i + 1 < argc) oki_writes_path = argv[++i];
		else if (strcmp(a, "--wav") == 0 && i + 1 < argc) wav_path = argv[++i];
		else if (strcmp(a, "--save-state") == 0 && i + 2 < argc) { save_state_frame = atoi(argv[++i]); save_state_path = argv[++i]; }
		else if (strcmp(a, "--load-state") == 0 && i + 1 < argc) load_state_path = argv[++i];
		else if (strcmp(a, "--accuracy") == 0 && i + 1 < argc)
		{
			const char *m = argv[++i];
			accuracy_mode = (strcmp(m, "board") == 0) ? GB_ACCURACY_BOARD : GB_ACCURACY_MAME;
		}
		else if (strcmp(a, "--no-slowdown") == 0) gb_program_set_slowdown(false);
		else if (strcmp(a, "--no-stack") == 0) no_stack = true;
		else { fprintf(stderr, "gb_headless: unknown option %s\n", a); return 1; }
	}

	gb_regions reg;
	const char *rerr = gb_regions_load(&reg, regions_path);
	if (rerr)
	{
		fprintf(stderr, "gb_headless: %s: %s\n", regions_path, rerr);
		return 1;
	}
	gb_video video;
	bool video_ready = false;
	if (pictures_path)
	{
		gb_gfx_roms gfx;
		if (gb_regions_gfx(&reg, &gfx) != 0 || gb_video_init(&video, &gfx) != 0)
		{
			fprintf(stderr, "gb_headless: cannot initialize video from %s\n", regions_path);
			gb_regions_free(&reg);
			return 1;
		}
		gb_video_set_accuracy(&video, (gb_accuracy_mode)accuracy_mode);
		video_ready = true;
	}
	gb_sound sound;
	if (sound_hashes_path || ym_writes_path || oki_writes_path || wav_path || save_state_path || load_state_path)
	{
		gb_sound_roms sroms;
		if (gb_regions_sound(&reg, &sroms) != 0)
		{
			fprintf(stderr, "gb_headless: cannot initialize sound from %s\n", regions_path);
			if (video_ready) gb_video_free(&video);
			gb_regions_free(&reg);
			return 1;
		}
		gb_sound_init(&sound, &sroms);
		sound.on_sample = wav_path ? on_sound_sample : NULL;
		sound.on_ym_write = ym_writes_path ? on_ym_write : NULL;
		sound.on_oki_write = oki_writes_path ? on_oki_write : NULL;
		g_sound = &sound;
	}
	gb.sound_latch = on_sound_latch;
	gb_program_on_irq = on_irq;

	const char *err = gb_program_start(reg.maincpu);
	if (err)
	{
		fprintf(stderr, "gb_headless: %s\n", err);
		if (video_ready) gb_video_free(&video);
		gb_regions_free(&reg);
		return 1;
	}

	gb_input_log ilog;
	gb_input_log_init(&ilog);
	const uint32_t prog_crc = gb_crc32(reg.maincpu, GB_PROGRAM_SIZE);

	input_change *changes = NULL;
	size_t change_count = 0, next_change = 0;
	if (inputs_path)
		changes = load_inputs(inputs_path, &change_count);
	while (next_change < change_count && changes[next_change].frame < 0)
		apply(&changes[next_change++]);
	gb_input_log_reset(&ilog, gb.dsw);

	int start_frame = 0;
	if (load_state_path)
	{
		uint64_t loaded_f = 0;
		uint32_t loaded_acc = 0;
		const char *serr = gb_state_load(load_state_path, &ilog, g_sound, &loaded_f, &loaded_acc, prog_crc);
		if (serr)
		{
			fprintf(stderr, "gb_headless: load-state %s: %s\n", load_state_path, serr);
			return 1;
		}
		start_frame = (int)loaded_f;
		while (next_change < change_count && changes[next_change].frame < start_frame)
		{
			if (changes[next_change].frame == start_frame - 1)
				apply(&changes[next_change]);
			next_change++;
		}
	}

	FILE *hashes = hashes_path ? fopen(hashes_path, "w") : NULL;
	FILE *dumps = dumps_path ? fopen(dumps_path, "wb") : NULL;
	FILE *pictures = pictures_path ? fopen(pictures_path, "wb") : NULL;
	FILE *sound_hashes = sound_hashes_path ? fopen(sound_hashes_path, "w") : NULL;
	g_irqs = irqs_path ? fopen(irqs_path, "w") : NULL;
	g_latch = latch_path ? fopen(latch_path, "w") : NULL;
	g_ym_writes = ym_writes_path ? fopen(ym_writes_path, "w") : NULL;
	g_oki_writes = oki_writes_path ? fopen(oki_writes_path, "w") : NULL;
	g_wav = wav_path ? fopen(wav_path, "wb") : NULL;
	if (g_wav)
		write_wav_header(g_wav, 0, GB_YM_SAMPLE_RATE);

	static uint8_t state[GB_STATE_SIZE];
	static uint32_t framebuffer[GB_SCREEN_WIDTH * GB_SCREEN_HEIGHT];
	for (int frame = start_frame; frame < frames; frame++)
	{
		if (save_state_path && frame == save_state_frame)
		{
			const char *serr = gb_state_save(save_state_path, &ilog, g_sound, (uint64_t)frame, 0u, prog_crc);
			if (serr)
			{
				fprintf(stderr, "gb_headless: save-state %s: %s\n", save_state_path, serr);
				return 1;
			}
		}
		gb_input_log_record(&ilog, (uint64_t)frame, gb.inputs, gb.system, gb.dsw3);
		gb_program_run_frame();
		if (g_sound)
		{
			gb_sound_run_until_68k(g_sound, gb_vblank_cycle((uint64_t)frame + 1u));
			if (sound_hashes)
				fprintf(sound_hashes, "%d %08x %04X\n", frame, gb_sound_ram_hash(g_sound), (unsigned)g_sound->cpu.pc);
		}
		if (hashes)
			fprintf(hashes, "%d %08x\n", frame, no_stack ? gb_state_hash_no_stack() : gb_state_hash());
		if (pictures && pictures_every > 0 && frame % pictures_every == 0)
		{
			gb_video_render(&video, framebuffer, (uint64_t)frame);
			fwrite(framebuffer, sizeof(uint32_t), GB_SCREEN_WIDTH * GB_SCREEN_HEIGHT, pictures);
		}
		const bool dumped = dumps && frame >= dumps_from && frame - dumps_from < dumps_count;
		if (dumped || frame == dump_frame)
		{
			gb_state_bytes(state);
			if (dumped)
				fwrite(state, 1, sizeof(state), dumps);
			if (frame == dump_frame)
			{
				FILE *out = fopen(dump_path, "wb");
				if (out) { fwrite(state, 1, sizeof(state), out); fclose(out); }
			}
		}
		while (next_change < change_count && changes[next_change].frame <= frame)
			apply(&changes[next_change++]);
	}

	if (hashes) fclose(hashes);
	if (dumps) fclose(dumps);
	if (pictures) fclose(pictures);
	if (sound_hashes) fclose(sound_hashes);
	if (g_irqs) fclose(g_irqs);
	if (g_latch) fclose(g_latch);
	if (g_ym_writes) fclose(g_ym_writes);
	if (g_oki_writes) fclose(g_oki_writes);
	if (g_wav) { write_wav_header(g_wav, g_wav_frames, GB_YM_SAMPLE_RATE); fclose(g_wav); }
	g_sound = NULL;
	gb_input_log_free(&ilog);
	free(changes);
	if (video_ready) gb_video_free(&video);
	gb_regions_free(&reg);
	return 0;
}
