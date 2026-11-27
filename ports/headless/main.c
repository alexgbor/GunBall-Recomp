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
#include "gunball/program.h"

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

static void on_irq(uint32_t index, uint64_t cycle)
{
	if (g_irqs)
		fprintf(g_irqs, "%u %llu 000000\n", (unsigned)index, (unsigned long long)cycle);
}

static void on_sound_latch(uint8_t value, uint64_t cycle)
{
	if (g_latch)
		fprintf(g_latch, "%llu %02x\n", (unsigned long long)cycle, (unsigned)value);
}

static uint8_t *read_program(const char *path)
{
	FILE *f = fopen(path, "rb");
	uint8_t *data, *program;
	long size;

	if (!f)
	{
		fprintf(stderr, "gb_headless: cannot open %s\n", path);
		exit(1);
	}
	fseek(f, 0, SEEK_END);
	size = ftell(f);
	fseek(f, 0, SEEK_SET);
	if (size < 4)
	{
		fprintf(stderr, "gb_headless: %s is too small\n", path);
		exit(1);
	}
	data = malloc((size_t)size);
	if (!data || fread(data, 1, (size_t)size, f) != (size_t)size)
	{
		fprintf(stderr, "gb_headless: failed reading %s\n", path);
		exit(1);
	}
	fclose(f);
	if (memcmp(data, "GBRG", 4) != 0)
	{
		fprintf(stderr, "gb_headless: %s is not a regions file (tools/gunball_rom.py --extract)\n", path);
		exit(1);
	}
	for (size_t at = 4; at + 20 <= (size_t)size;)
	{
		char name[17];
		const uint32_t rsize = (uint32_t)data[at + 16] | (uint32_t)data[at + 17] << 8
			| (uint32_t)data[at + 18] << 16 | (uint32_t)data[at + 19] << 24;
		memcpy(name, data + at, 16);
		name[16] = '\0';
		if (strcmp(name, "maincpu") == 0)
		{
			if (at + 20 + GB_PROGRAM_SIZE > (size_t)size)
			{
				fprintf(stderr, "gb_headless: truncated maincpu in %s\n", path);
				exit(1);
			}
			program = malloc(GB_PROGRAM_SIZE);
			memcpy(program, data + at + 20, GB_PROGRAM_SIZE);
			free(data);
			return program;
		}
		at += 20u + rsize;
	}
	fprintf(stderr, "gb_headless: no maincpu region in %s\n", path);
	exit(1);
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
	const char *regions = "build/gunball.regions";
	const char *hashes_path = NULL, *dumps_path = NULL, *dump_path = NULL;
	const char *irqs_path = NULL, *latch_path = NULL, *inputs_path = NULL;
	int frames = 600, dump_frame = -1, dumps_from = 0, dumps_count = 1 << 30;
	bool no_stack = false;

	for (int i = 1; i < argc; i++)
	{
		const char *a = argv[i];
		if (strcmp(a, "--regions") == 0 && i + 1 < argc) regions = argv[++i];
		else if (strcmp(a, "--frames") == 0 && i + 1 < argc) frames = atoi(argv[++i]);
		else if (strcmp(a, "--hashes") == 0 && i + 1 < argc) hashes_path = argv[++i];
		else if (strcmp(a, "--dumps") == 0 && i + 1 < argc) dumps_path = argv[++i];
		else if (strcmp(a, "--dumps-from") == 0 && i + 1 < argc) dumps_from = atoi(argv[++i]);
		else if (strcmp(a, "--dumps-count") == 0 && i + 1 < argc) dumps_count = atoi(argv[++i]);
		else if (strcmp(a, "--dump") == 0 && i + 2 < argc) { dump_frame = atoi(argv[++i]); dump_path = argv[++i]; }
		else if (strcmp(a, "--irqs") == 0 && i + 1 < argc) irqs_path = argv[++i];
		else if (strcmp(a, "--latch") == 0 && i + 1 < argc) latch_path = argv[++i];
		else if (strcmp(a, "--inputs") == 0 && i + 1 < argc) inputs_path = argv[++i];
		else if (strcmp(a, "--no-slowdown") == 0) gb_program_set_slowdown(false);
		else if (strcmp(a, "--no-stack") == 0) no_stack = true;
		else { fprintf(stderr, "gb_headless: unknown option %s\n", a); return 1; }
	}

	uint8_t *program = read_program(regions);
	gb.sound_latch = on_sound_latch;
	gb_program_on_irq = on_irq;

	const char *err = gb_program_start(program);
	if (err)
	{
		fprintf(stderr, "gb_headless: %s\n", err);
		return 1;
	}

	input_change *changes = NULL;
	size_t change_count = 0, next_change = 0;
	if (inputs_path)
		changes = load_inputs(inputs_path, &change_count);
	while (next_change < change_count && changes[next_change].frame < 0)
		apply(&changes[next_change++]);

	FILE *hashes = hashes_path ? fopen(hashes_path, "w") : NULL;
	FILE *dumps = dumps_path ? fopen(dumps_path, "wb") : NULL;
	g_irqs = irqs_path ? fopen(irqs_path, "w") : NULL;
	g_latch = latch_path ? fopen(latch_path, "w") : NULL;

	static uint8_t state[GB_STATE_SIZE];
	for (int frame = 0; frame < frames; frame++)
	{
		gb_program_run_frame();
		if (hashes)
			fprintf(hashes, "%d %08x\n", frame, no_stack ? gb_state_hash_no_stack() : gb_state_hash());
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
	if (g_irqs) fclose(g_irqs);
	if (g_latch) fclose(g_latch);
	free(changes);
	free(program);
	return 0;
}
