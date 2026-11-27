/*
    Name:        regions.c
    Description: reader for the extracted Gun Ball ROM regions file (GBRG format from tools/gunball_rom.py --extract)
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
*/
#include "gunball/regions.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *gb_regions_load(gb_regions *r, const char *path)
{
	FILE *f;
	long size;
	uint8_t *data;

	memset(r, 0, sizeof(*r));
	f = fopen(path, "rb");
	if (!f)
		return "cannot open regions file";
	if (fseek(f, 0, SEEK_END) != 0)
	{
		fclose(f);
		return "cannot seek regions file";
	}
	size = ftell(f);
	if (size < 4 || fseek(f, 0, SEEK_SET) != 0)
	{
		fclose(f);
		return "regions file is too small";
	}
	data = (uint8_t *)malloc((size_t)size);
	if (!data)
	{
		fclose(f);
		return "out of memory loading regions";
	}
	if (fread(data, 1, (size_t)size, f) != (size_t)size)
	{
		free(data);
		fclose(f);
		return "failed reading regions file";
	}
	fclose(f);

	if (memcmp(data, "GBRG", 4) != 0)
	{
		free(data);
		return "not a GBRG regions file (run tools/gunball_rom.py --extract)";
	}

	r->raw = data;
	r->raw_size = (size_t)size;

	for (size_t at = 4; at + 20 <= r->raw_size;)
	{
		char name[17];
		const uint32_t rsize = (uint32_t)data[at + 16]
			| ((uint32_t)data[at + 17] << 8)
			| ((uint32_t)data[at + 18] << 16)
			| ((uint32_t)data[at + 19] << 24);
		if (at + 20u + (size_t)rsize > r->raw_size)
		{
			gb_regions_free(r);
			return "truncated region in regions file";
		}
		memcpy(name, data + at, 16);
		name[16] = '\0';
		const uint8_t *payload = data + at + 20;

		if (strcmp(name, "maincpu") == 0) { r->maincpu = payload; r->maincpu_size = rsize; }
		else if (strcmp(name, "audiocpu") == 0) { r->audiocpu = payload; r->audiocpu_size = rsize; }
		else if (strcmp(name, "chars") == 0) { r->chars = payload; r->chars_size = rsize; }
		else if (strcmp(name, "tiles1") == 0) { r->tiles1 = payload; r->tiles1_size = rsize; }
		else if (strcmp(name, "tiles2") == 0) { r->tiles2 = payload; r->tiles2_size = rsize; }
		else if (strcmp(name, "sprites1") == 0) { r->sprites1 = payload; r->sprites1_size = rsize; }
		else if (strcmp(name, "sprites2") == 0) { r->sprites2 = payload; r->sprites2_size = rsize; }
		else if (strcmp(name, "oki1") == 0) { r->oki1 = payload; r->oki1_size = rsize; }
		else if (strcmp(name, "oki2") == 0) { r->oki2 = payload; r->oki2_size = rsize; }
		else if (strcmp(name, "proms") == 0) { r->proms = payload; r->proms_size = rsize; }

		at += 20u + (size_t)rsize;
	}

	if (!r->maincpu || r->maincpu_size < 0x100000u)
	{
		gb_regions_free(r);
		return "missing or short maincpu region";
	}
	return NULL;
}

void gb_regions_free(gb_regions *r)
{
	free(r->raw);
	memset(r, 0, sizeof(*r));
}

int gb_regions_gfx(const gb_regions *r, gb_gfx_roms *out)
{
	if (!r->chars || r->chars_size < GB_CHARS_SIZE
		|| !r->tiles1 || r->tiles1_size < GB_TILES1_SIZE
		|| !r->tiles2 || r->tiles2_size < GB_TILES2_SIZE
		|| !r->sprites1 || r->sprites1_size < GB_SPRITES1_SIZE
		|| !r->sprites2 || r->sprites2_size < GB_SPRITES2_SIZE)
		return -1;

	out->chars = r->chars;
	out->tiles1 = r->tiles1;
	out->tiles2 = r->tiles2;
	out->sprites1 = r->sprites1;
	out->sprites2 = r->sprites2;
	out->proms = (r->proms && r->proms_size >= GB_PROMS_SIZE) ? r->proms : NULL;
	return 0;
}

int gb_regions_sound(const gb_regions *r, gb_sound_roms *out)
{
	if (!r->audiocpu || r->audiocpu_size < GB_AUDIOCPU_SIZE
		|| !r->oki1 || r->oki1_size < GB_OKI_ROM_SIZE
		|| !r->oki2 || r->oki2_size < GB_OKI_ROM_SIZE)
		return -1;

	out->audiocpu = r->audiocpu;
	out->oki1 = r->oki1;
	out->oki2 = r->oki2;
	return 0;
}
