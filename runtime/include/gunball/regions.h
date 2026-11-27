/*
    Name:        regions.h
    Description: reader for the extracted Gun Ball ROM regions file (build/gunball.regions, written by
                 tools/gunball_rom.py --extract)
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
*/
#ifndef GUNBALL_REGIONS_H
#define GUNBALL_REGIONS_H

#include <stddef.h>
#include <stdint.h>

#include "gunball/sound.h"
#include "gunball/video.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct gb_regions {
	uint8_t *raw;           /* backing buffer (owns all pointers below) */
	size_t raw_size;

	const uint8_t *maincpu;  size_t maincpu_size;
	const uint8_t *audiocpu; size_t audiocpu_size;
	const uint8_t *chars;    size_t chars_size;
	const uint8_t *tiles1;   size_t tiles1_size;
	const uint8_t *tiles2;   size_t tiles2_size;
	const uint8_t *sprites1; size_t sprites1_size;
	const uint8_t *sprites2; size_t sprites2_size;
	const uint8_t *oki1;     size_t oki1_size;
	const uint8_t *oki2;     size_t oki2_size;
	const uint8_t *proms;    size_t proms_size;
} gb_regions;

/* Loads a GBRG file produced by tools/gunball_rom.py --extract. Returns NULL on success, or an error message. */
const char *gb_regions_load(gb_regions *r, const char *path);
void gb_regions_free(gb_regions *r);

/* Fills a gb_gfx_roms view from loaded regions. Returns 0 on success, -1 if any graphics region is missing/short. */
int gb_regions_gfx(const gb_regions *r, gb_gfx_roms *out);

/* Fills a gb_sound_roms view from loaded regions. Returns 0 on success, -1 if any sound region is missing/short. */
int gb_regions_sound(const gb_regions *r, gb_sound_roms *out);

#ifdef __cplusplus
}
#endif

#endif
