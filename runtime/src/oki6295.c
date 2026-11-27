/*
    Name:        oki6295.c
    Description: OKI MSM6295 4-voice ADPCM sound chip
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
    After MAME 0.289's src/devices/sound/okim6295.cpp (BSD-3-Clause, Mirko Buffoni, Aaron Giles) and
    src/devices/sound/okiadpcm.cpp (BSD-3-Clause, Andrew Gardner, Aaron Giles).
*/
#include "gunball/oki6295.h"

#include <math.h>
#include <string.h>

static const uint8_t VOLUME_NUM[16] = {
	0x20, 0x16, 0x10, 0x0b, 0x08, 0x06, 0x04, 0x03,
	0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
};

static const int8_t INDEX_SHIFT[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };

static int s_tables_ready = 0;
static int32_t s_diff_lookup[49 * 16];

static void ensure_tables(void)
{
	if (s_tables_ready)
		return;
	s_tables_ready = 1;

	static const int8_t nbl2bit[16][4] = {
		{  1, 0, 0, 0 }, {  1, 0, 0, 1 }, {  1, 0, 1, 0 }, {  1, 0, 1, 1 },
		{  1, 1, 0, 0 }, {  1, 1, 0, 1 }, {  1, 1, 1, 0 }, {  1, 1, 1, 1 },
		{ -1, 0, 0, 0 }, { -1, 0, 0, 1 }, { -1, 0, 1, 0 }, { -1, 0, 1, 1 },
		{ -1, 1, 0, 0 }, { -1, 1, 0, 1 }, { -1, 1, 1, 0 }, { -1, 1, 1, 1 }
	};

	for (int step = 0; step <= 48; step++)
	{
		const int stepval = (int)floor(16.0 * pow(11.0 / 10.0, (double)step));
		for (int nib = 0; nib < 16; nib++)
		{
			s_diff_lookup[step * 16 + nib] = nbl2bit[nib][0] *
				(stepval * nbl2bit[nib][1]
				 + (stepval / 2) * nbl2bit[nib][2]
				 + (stepval / 4) * nbl2bit[nib][3]
				 + (stepval / 8));
		}
	}
}

static inline uint8_t rom_read(const gb_oki6295 *oki, uint32_t addr)
{
	if (!oki->rom || oki->rom_size == 0)
		return 0;
	const uint32_t full = oki->bank_offset + (addr & 0x3ffffu);
	return oki->rom[full % oki->rom_size];
}

static int16_t adpcm_clock(gb_oki_voice *v, uint8_t nibble)
{
	v->signal += s_diff_lookup[v->step * 16 + (nibble & 15u)];
	if (v->signal > 2047)
		v->signal = 2047;
	else if (v->signal < -2048)
		v->signal = -2048;

	v->step += INDEX_SHIFT[nibble & 7u];
	if (v->step > 48)
		v->step = 48;
	else if (v->step < 0)
		v->step = 0;

	return (int16_t)v->signal;
}

void gb_oki6295_init(gb_oki6295 *oki, const uint8_t *rom, size_t rom_size)
{
	ensure_tables();
	memset(oki, 0, sizeof(*oki));
	oki->rom = rom;
	oki->rom_size = rom_size;
	oki->command = -1;
}

void gb_oki6295_reset(gb_oki6295 *oki)
{
	for (int i = 0; i < GB_OKI6295_VOICES; i++)
		oki->voice[i].playing = 0;
}

void gb_oki6295_set_bank(gb_oki6295 *oki, int bank)
{
	oki->bank_offset = (bank & 1) ? 0x40000u : 0u;
}

uint8_t gb_oki6295_read(const gb_oki6295 *oki)
{
	uint8_t result = 0xf0u;
	for (int i = 0; i < GB_OKI6295_VOICES; i++)
		if (oki->voice[i].playing)
			result |= (uint8_t)(1u << i);
	return result;
}

void gb_oki6295_write(gb_oki6295 *oki, uint8_t data)
{
	if (oki->command != -1)
	{
		int voicemask = data >> 4;
		for (int i = 0; i < GB_OKI6295_VOICES; i++, voicemask >>= 1)
		{
			if (voicemask & 1)
			{
				gb_oki_voice *v = &oki->voice[i];
				if (!v->playing)
				{
					const uint32_t base = (uint32_t)oki->command * 8u;
					const uint32_t start = (((uint32_t)rom_read(oki, base + 0) << 16)
						| ((uint32_t)rom_read(oki, base + 1) << 8)
						| (uint32_t)rom_read(oki, base + 2)) & 0x3ffffu;
					const uint32_t stop = (((uint32_t)rom_read(oki, base + 3) << 16)
						| ((uint32_t)rom_read(oki, base + 4) << 8)
						| (uint32_t)rom_read(oki, base + 5)) & 0x3ffffu;
					if (start < stop)
					{
						v->playing = 1;
						v->base_offset = start;
						v->sample = 0;
						v->count = 2u * (stop - start + 1u);
						v->signal = 0;
						v->step = 0;
						v->volume = VOLUME_NUM[data & 0x0fu];
					}
				}
			}
		}
		oki->command = -1;
	}
	else if (data & 0x80u)
	{
		oki->command = data & 0x7fu;
	}
	else
	{
		int voicemask = data >> 3;
		for (int i = 0; i < GB_OKI6295_VOICES; i++, voicemask >>= 1)
			if (voicemask & 1)
				oki->voice[i].playing = 0;
	}
}

double gb_oki6295_generate(gb_oki6295 *oki)
{
	double sum = 0.0;
	for (int i = 0; i < GB_OKI6295_VOICES; i++)
	{
		gb_oki_voice *v = &oki->voice[i];
		if (!v->playing)
			continue;
		const uint8_t byte = rom_read(oki, v->base_offset + (v->sample >> 1));
		const uint8_t nibble = (uint8_t)(byte >> (((v->sample & 1u) << 2) ^ 4u));
		const int16_t sig = adpcm_clock(v, nibble);
		/* okim6295.cpp line 352: add_int(0, idx, sig * (volume / 32.0), 2048) */
		sum += ((double)sig * ((double)v->volume / 32.0)) / 2048.0;
		if (++v->sample >= v->count)
			v->playing = 0;
	}
	return sum;
}
