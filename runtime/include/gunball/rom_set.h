/*
    Name:        rom_set.h
    Description: loads Gun Ball's ROM set (MAME's gunball.zip and parent nitrobal.zip, or loose files) directly
                 into decrypted memory regions ready for the board, video, and sound runtime
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
    After MAME 0.289's src/mame/dataeast/rohga.cpp (ROM_START(gunball), ROM_START(nitrobal), init_nitrobal) and
    src/mame/dataeast/decocrpt.cpp (deco56/deco74 graphics decryption). Files are matched by CRC-32 and size.
*/
#ifndef GUNBALL_ROM_SET_H
#define GUNBALL_ROM_SET_H

#include "gunball/board.h"
#include "gunball/sound.h"
#include "gunball/video.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GB_ROM_FILES 22

typedef struct gb_rom_set {
	uint8_t *maincpu;    /* 1 MB (0x100000) big-endian 68000 program ROM */
	uint8_t *audiocpu;   /* 64 KB (0x10000) HuC6280 sound ROM */
	uint8_t *chars;      /* 128 KB (0x20000), decrypted via deco56 on finalize */
	uint8_t *tiles1;     /* 1 MB (0x100000), decrypted via deco56 on finalize */
	uint8_t *tiles2;     /* 2 MB (0x200000), decrypted via deco74 on finalize */
	uint8_t *sprites1;   /* 3 MB (0x300000) */
	uint8_t *sprites2;   /* 512 KB (0x80000) */
	uint8_t *oki1;       /* 512 KB (0x80000) */
	uint8_t *oki2;       /* 512 KB (0x80000) */
	uint8_t *proms;      /* 1 KB (0x400) */
	uint8_t found[GB_ROM_FILES];
	int decrypted;
} gb_rom_set;

/* Allocates and zeroes region buffers; returns 0 on success, -1 on OOM. */
int gb_rom_set_init(gb_rom_set *set);
void gb_rom_set_free(gb_rom_set *set);

/* Adds any still-missing ROM files found at 'place' (.zip or folder containing gunball.zip/nitrobal.zip/files).
   Returns number of newly found ROM files. */
int gb_rom_set_add(gb_rom_set *set, const char *place);

/* Returns count of still-missing files (0 = complete). If 'names' != NULL, fills comma-separated missing names. */
int gb_rom_set_missing(const gb_rom_set *set, char *names, size_t size);

/* Decrypts chars (deco56), tiles1 (deco56), and tiles2 (deco74) once the set is complete (idempotent). */
void gb_rom_set_finalize(gb_rom_set *set);

/* Views into the finalized regions for gb_video_init and gb_sound_init. */
gb_gfx_roms gb_rom_set_gfx(const gb_rom_set *set);
gb_sound_roms gb_rom_set_sound(const gb_rom_set *set);

#ifdef __cplusplus
}
#endif

#endif
