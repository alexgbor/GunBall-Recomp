/*
    Name:        rom_set.c
    Description: loads Gun Ball's 22 ROM files from gunball.zip/nitrobal.zip or loose files, verifies CRC-32,
                 and decrypts chars/tiles1 (deco56) and tiles2 (deco74) (gunball/rom_set.h)
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
    After MAME 0.289's rohga.cpp (ROM_START(gunball), init_nitrobal) and decocrpt.cpp (deco_decrypt).
*/
#include "gunball/rom_set.h"
#include "gunball/inflate.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern const uint16_t gb_xor_masks[16];
extern const uint8_t  gb_swap_patterns[128];
extern const uint8_t  gb_deco56_xor_table[0x800];
extern const uint16_t gb_deco56_address_table[0x800];
extern const uint8_t  gb_deco56_swap_table[0x800];
extern const uint8_t  gb_deco74_xor_table[0x800];
extern const uint16_t gb_deco74_address_table[0x800];
extern const uint8_t  gb_deco74_swap_table[0x800];

enum {
	REG_MAINCPU, REG_AUDIOCPU, REG_CHARS, REG_TILES1, REG_TILES2,
	REG_SPRITES1, REG_SPRITES2, REG_OKI1, REG_OKI2, REG_PROMS
};

typedef struct {
	const char *name;
	uint32_t size;
	uint32_t crc;
	int region;
	uint32_t offset;
	uint32_t step;
} rom_entry;

/* ROM_START(gunball) + parent ROM_START(nitrobal) in MAME 0.289 (rohga.cpp) */
static const rom_entry FILES[GB_ROM_FILES] = {
	{ "jc01.3d",   0x20000,  0x61bfa998u, REG_MAINCPU,  0x000000, 2 },
	{ "jc00.3b",   0x20000,  0x73ba8f74u, REG_MAINCPU,  0x000001, 2 },
	{ "jc03.5d",   0x20000,  0x19231612u, REG_MAINCPU,  0x040000, 2 },
	{ "jc02.5b",   0x20000,  0xa254f34cu, REG_MAINCPU,  0x040001, 2 },
	{ "jc05-3.6d", 0x40000,  0xf750a709u, REG_MAINCPU,  0x080000, 2 },
	{ "jc04-3.6b", 0x40000,  0xad711767u, REG_MAINCPU,  0x080001, 2 },
	{ "jl08.r20",  0x10000,  0x93d93fe1u, REG_AUDIOCPU, 0x000000, 1 },
	{ "jl06.d10",  0x10000,  0x91cf668eu, REG_CHARS,    0x000000, 2 },
	{ "jl07.d12",  0x10000,  0xe61d0e42u, REG_CHARS,    0x000001, 2 },
	{ "mav00.b10", 0x80000,  0x34785d97u, REG_TILES1,   0x000000, 1 },
	{ "mav01.b12", 0x80000,  0x8b531b16u, REG_TILES1,   0x080000, 1 },
	{ "mav02.b16", 0x100000, 0x20723bf7u, REG_TILES2,   0x000000, 1 },
	{ "mav03.e16", 0x100000, 0xef6195f0u, REG_TILES2,   0x100000, 1 },
	{ "mav04.b19", 0x100000, 0x8ba48385u, REG_SPRITES1, 0x000000, 1 },
	{ "mav05.e19", 0x100000, 0xd92d769cu, REG_SPRITES1, 0x180000, 1 },
	{ "mav06.b20", 0x80000,  0xae6201a5u, REG_SPRITES1, 0x100000, 1 },
	{ "mav07.e20", 0x80000,  0x5fc10ccdu, REG_SPRITES1, 0x280000, 1 },
	{ "mav08.b23", 0x40000,  0x64966576u, REG_SPRITES2, 0x000000, 1 },
	{ "mav09.e23", 0x40000,  0x1ce7b51au, REG_SPRITES2, 0x040000, 1 },
	{ "mav10.r17", 0x80000,  0x8ad734b0u, REG_OKI1,     0x000000, 1 },
	{ "mav11.r19", 0x80000,  0xef513908u, REG_OKI2,     0x000000, 1 },
	{ "jn-00.17l", 0x400,    0x6ac77b84u, REG_PROMS,    0x000000, 1 },
};

#define LARGEST_FILE 0x100000u
#define LARGEST_ZIP  (32u << 20)

static uint8_t *region_ptr(gb_rom_set *set, int r)
{
	switch (r)
	{
	case REG_MAINCPU:  return set->maincpu;
	case REG_AUDIOCPU: return set->audiocpu;
	case REG_CHARS:    return set->chars;
	case REG_TILES1:   return set->tiles1;
	case REG_TILES2:   return set->tiles2;
	case REG_SPRITES1: return set->sprites1;
	case REG_SPRITES2: return set->sprites2;
	case REG_OKI1:     return set->oki1;
	case REG_OKI2:     return set->oki2;
	default:           return set->proms;
	}
}

int gb_rom_set_init(gb_rom_set *set)
{
	memset(set, 0, sizeof(*set));
	set->maincpu  = (uint8_t *)calloc(1, GB_PROGRAM_SIZE);
	set->audiocpu = (uint8_t *)calloc(1, GB_AUDIOCPU_SIZE);
	set->chars    = (uint8_t *)calloc(1, GB_CHARS_SIZE);
	set->tiles1   = (uint8_t *)calloc(1, GB_TILES1_SIZE);
	set->tiles2   = (uint8_t *)calloc(1, GB_TILES2_SIZE);
	set->sprites1 = (uint8_t *)calloc(1, GB_SPRITES1_SIZE);
	set->sprites2 = (uint8_t *)calloc(1, GB_SPRITES2_SIZE);
	set->oki1     = (uint8_t *)calloc(1, GB_OKI_ROM_SIZE);
	set->oki2     = (uint8_t *)calloc(1, GB_OKI_ROM_SIZE);
	set->proms    = (uint8_t *)calloc(1, GB_PROMS_SIZE);
	if (!set->maincpu || !set->audiocpu || !set->chars || !set->tiles1 || !set->tiles2
		|| !set->sprites1 || !set->sprites2 || !set->oki1 || !set->oki2 || !set->proms)
	{
		gb_rom_set_free(set);
		return -1;
	}
	return 0;
}

void gb_rom_set_free(gb_rom_set *set)
{
	free(set->maincpu);
	free(set->audiocpu);
	free(set->chars);
	free(set->tiles1);
	free(set->tiles2);
	free(set->sprites1);
	free(set->sprites2);
	free(set->oki1);
	free(set->oki2);
	free(set->proms);
	memset(set, 0, sizeof(*set));
}

static int find_wanted(const gb_rom_set *set, uint32_t crc, uint32_t size)
{
	for (int i = 0; i < GB_ROM_FILES; i++)
		if (!set->found[i] && FILES[i].crc == crc && FILES[i].size == size)
			return i;
	return -1;
}

static int take_file(gb_rom_set *set, int index, const uint8_t *data, size_t size)
{
	if (size != FILES[index].size || gb_crc32(data, size) != FILES[index].crc)
		return 0;
	uint8_t *dst = region_ptr(set, FILES[index].region) + FILES[index].offset;
	const uint32_t step = FILES[index].step;
	if (step == 1u)
	{
		memcpy(dst, data, size);
	}
	else
	{
		for (size_t i = 0; i < size; i++)
			dst[i * step] = data[i];
	}
	set->found[index] = 1;
	set->decrypted = 0;
	return 1;
}

static uint8_t *read_whole_file(const char *path, size_t limit, size_t *out_size)
{
	FILE *f = fopen(path, "rb");
	if (!f)
		return NULL;
	uint8_t *buf = NULL;
	if (fseek(f, 0, SEEK_END) == 0)
	{
		const long len = ftell(f);
		if (len > 0 && (size_t)len <= limit && fseek(f, 0, SEEK_SET) == 0)
		{
			buf = (uint8_t *)malloc((size_t)len);
			if (buf && fread(buf, 1, (size_t)len, f) != (size_t)len)
			{
				free(buf);
				buf = NULL;
			}
			*out_size = (size_t)len;
		}
	}
	fclose(f);
	return buf;
}

static inline uint32_t le16(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8); }
static inline uint32_t le32(const uint8_t *p) { return le16(p) | (le16(p + 2) << 16); }

static int add_zip_mem(gb_rom_set *set, const uint8_t *zip, size_t size)
{
	if (size < 22)
		return 0;
	size_t end = size - 22;
	const size_t lowest = size > 22 + 0xffffu ? size - 22 - 0xffffu : 0;
	while (le32(zip + end) != 0x06054b50u)
	{
		if (end == lowest)
			return 0;
		end--;
	}
	const uint32_t entries = le16(zip + end + 10);
	size_t at = le32(zip + end + 16);
	uint8_t *scratch = (uint8_t *)malloc(LARGEST_FILE);
	if (!scratch)
		return 0;
	int count = 0;
	for (uint32_t i = 0; i < entries; i++)
	{
		if (at + 46 > size || le32(zip + at) != 0x02014b50u)
			break;
		const uint32_t method   = le16(zip + at + 10);
		const uint32_t crc      = le32(zip + at + 16);
		const uint32_t packed   = le32(zip + at + 20);
		const uint32_t unpacked = le32(zip + at + 24);
		const size_t local      = le32(zip + at + 42);
		at += 46 + le16(zip + at + 28) + le16(zip + at + 30) + le16(zip + at + 32);
		const int idx = find_wanted(set, crc, unpacked);
		if (idx < 0 || local + 30 > size || le32(zip + local) != 0x04034b50u)
			continue;
		const size_t start = local + 30 + le16(zip + local + 26) + le16(zip + local + 28);
		if (start + packed > size)
			continue;
		if (method == 0 && packed == unpacked)
			count += take_file(set, idx, zip + start, unpacked);
		else if (method == 8 && unpacked <= LARGEST_FILE
			&& gb_inflate(zip + start, packed, scratch, unpacked) == (long)unpacked)
			count += take_file(set, idx, scratch, unpacked);
	}
	free(scratch);
	return count;
}

static int add_zip_file(gb_rom_set *set, const char *path)
{
	size_t size = 0;
	uint8_t *zip = read_whole_file(path, LARGEST_ZIP, &size);
	if (!zip)
		return 0;
	const int count = add_zip_mem(set, zip, size);
	free(zip);
	return count;
}

static int add_folder_files(gb_rom_set *set, const char *folder)
{
	int count = 0;
	for (int i = 0; i < GB_ROM_FILES; i++)
	{
		if (set->found[i])
			continue;
		char path[1024];
		size_t size = 0;
		snprintf(path, sizeof(path), "%s/%s", folder, FILES[i].name);
		uint8_t *data = read_whole_file(path, LARGEST_FILE, &size);
		if (data)
		{
			count += take_file(set, i, data, size);
			free(data);
		}
	}
	return count;
}

static int ends_with_zip(const char *path)
{
	const size_t len = strlen(path);
	if (len < 4)
		return 0;
	const char *e = path + len - 4;
	return e[0] == '.' && (e[1] | 0x20) == 'z' && (e[2] | 0x20) == 'i' && (e[3] | 0x20) == 'p';
}

int gb_rom_set_add(gb_rom_set *set, const char *place)
{
	if (!place || !place[0])
		return 0;
	if (ends_with_zip(place))
		return add_zip_file(set, place);
	static const char *const sets[2] = { "gunball", "nitrobal" };
	int count = 0;
	char path[1024];
	for (int i = 0; i < 2; i++)
	{
		snprintf(path, sizeof(path), "%s/%s.zip", place, sets[i]);
		count += add_zip_file(set, path);
		snprintf(path, sizeof(path), "%s/%s", place, sets[i]);
		count += add_folder_files(set, path);
	}
	return count + add_folder_files(set, place);
}

int gb_rom_set_missing(const gb_rom_set *set, char *names, size_t size)
{
	int missing = 0;
	size_t used = 0;
	if (names && size)
		names[0] = '\0';
	for (int i = 0; i < GB_ROM_FILES; i++)
	{
		if (set->found[i])
			continue;
		if (names && used < size)
			used += (size_t)snprintf(names + used, size - used, "%s%s", missing ? ", " : "", FILES[i].name);
		missing++;
	}
	return missing;
}

/* deco_decrypt (decocrpt.cpp): 0x800-word blocks, address scramble, XOR mask, 16-bit bitswap */
static void decrypt_region(uint8_t *buf, size_t bytes,
	const uint8_t *xor_table, const uint16_t *addr_table, const uint8_t *swap_table)
{
	const size_t words = bytes >> 1;
	uint8_t *out = (uint8_t *)malloc(bytes);
	if (!out)
		return;
	for (size_t i = 0; i < words; i++)
	{
		const size_t idx = i & 0x7ffu;
		const size_t address = (i & ~(size_t)0x7ffu) | addr_table[idx];
		const uint16_t raw = (uint16_t)(((uint16_t)buf[2 * address] << 8) | buf[2 * address + 1]);
		const uint16_t value = (uint16_t)(raw ^ gb_xor_masks[xor_table[address & 0x7ffu]]);
		const uint8_t *pat = &gb_swap_patterns[(size_t)swap_table[idx] * 16u];
		uint16_t res = 0;
		for (int bit = 0; bit < 16; bit++)
			res |= (uint16_t)(((value >> pat[bit]) & 1u) << (15 - bit));
		out[2 * i]     = (uint8_t)(res >> 8);
		out[2 * i + 1] = (uint8_t)(res & 0xffu);
	}
	memcpy(buf, out, bytes);
	free(out);
}

void gb_rom_set_finalize(gb_rom_set *set)
{
	if (set->decrypted)
		return;
	decrypt_region(set->chars,  GB_CHARS_SIZE,  gb_deco56_xor_table, gb_deco56_address_table, gb_deco56_swap_table);
	decrypt_region(set->tiles1, GB_TILES1_SIZE, gb_deco56_xor_table, gb_deco56_address_table, gb_deco56_swap_table);
	decrypt_region(set->tiles2, GB_TILES2_SIZE, gb_deco74_xor_table, gb_deco74_address_table, gb_deco74_swap_table);
	set->decrypted = 1;
}

gb_gfx_roms gb_rom_set_gfx(const gb_rom_set *set)
{
	gb_gfx_roms g;
	g.chars    = set->chars;
	g.tiles1   = set->tiles1;
	g.tiles2   = set->tiles2;
	g.sprites1 = set->sprites1;
	g.sprites2 = set->sprites2;
	g.proms    = set->proms;
	return g;
}

gb_sound_roms gb_rom_set_sound(const gb_rom_set *set)
{
	gb_sound_roms s;
	s.audiocpu = set->audiocpu;
	s.oki1     = set->oki1;
	s.oki2     = set->oki2;
	return s;
}
