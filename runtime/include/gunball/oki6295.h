/*
    Name:        oki6295.h
    Description: OKI MSM6295 4-voice ADPCM sound chip (256 KB banked ROM, pin 7 high / 132)
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
    After MAME 0.289's src/devices/sound/okim6295.cpp (BSD-3-Clause, Mirko Buffoni, Aaron Giles) and
    src/devices/sound/okiadpcm.cpp (BSD-3-Clause, Andrew Gardner, Aaron Giles).
*/
#ifndef GUNBALL_OKI6295_H
#define GUNBALL_OKI6295_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GB_OKI6295_VOICES 4

typedef struct gb_oki_voice {
	int playing;
	uint32_t base_offset;
	uint32_t sample;
	uint32_t count;
	int32_t signal;      /* -2048..2047 */
	int32_t step;        /* 0..48 */
	uint8_t volume;      /* raw numerator out of 32 (0x20, 0x16, ...) */
} gb_oki_voice;

typedef struct gb_oki6295 {
	const uint8_t *rom;
	size_t rom_size;
	uint32_t bank_offset;   /* 0 or 0x40000 */
	int command;            /* -1 when idle, else pending sample 0..127 */
	gb_oki_voice voice[GB_OKI6295_VOICES];
} gb_oki6295;

void gb_oki6295_init(gb_oki6295 *oki, const uint8_t *rom, size_t rom_size);
void gb_oki6295_reset(gb_oki6295 *oki);
void gb_oki6295_set_bank(gb_oki6295 *oki, int bank);

uint8_t gb_oki6295_read(const gb_oki6295 *oki);
void gb_oki6295_write(gb_oki6295 *oki, uint8_t data);

/* Generates one sample at the chip's native rate (clock / 132), normalized to MAME's stream range (signal / 2048) */
double gb_oki6295_generate(gb_oki6295 *oki);

#ifdef __cplusplus
}
#endif

#endif
