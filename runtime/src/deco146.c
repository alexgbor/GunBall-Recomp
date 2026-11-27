/*
    Name:        deco146.c
    Description: the DECO 146 (protection and I/O), its RAM banks, latch, XOR and mask registers, chip selects and
                 sound latch
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
    After MAME 0.289's src/mame/dataeast/deco146.cpp (BSD-3-Clause; David Haywood, Charles MacDonald): write_data,
    read_data, read_protport, write_protport, read_data_getloc, soundlatch_r, device_start, device_reset; the 146's
    constants (bankswap read address 0x78, magic read XOR 0x44A, XOR port 0x2C, mask port 0x36, sound latch port 0x64)
    and nitrobal's wiring (address lines reversed, the magic XOR on). Its table: deco146_table.c.
*/
#include "gunball/deco146.h"

#include <string.h>

enum {
	BANKSWAP_READ_ADDRESS = 0x78,
	MAGIC_READ_XOR = 0x44A,
	XOR_PORT = 0x2C,
	MASK_PORT = 0x36,
	SOUNDLATCH_PORT = 0x64,
	CONFIG_REGION = 0x8,
};

#define COMBINE(target, data, mask) ((target) = (uint16_t)(((target) & ~(mask)) | ((data) & (mask))))

/* set_interface_scramble_reverse: bitswap<16>(address >> 1, 15..10, 0, 1, ..., 9) << 1, the lower 10 lines reversed */
static uint16_t external_scramble(uint16_t address)
{
	uint16_t word = (uint16_t)(address >> 1);
	uint16_t out = word & 0xFC00u;
	for (int bit = 0; bit < 10; bit++)
		if (word & (1u << bit))
			out |= (uint16_t)(1u << (9 - bit));
	return (uint16_t)(out << 1);
}

void gb_deco146_start(gb_deco146 *chip)
{
	memset(chip, 0, sizeof(*chip));
	for (int bank = 0; bank < 2; bank++)
		for (int i = 0; i < 0x80; i++)
			chip->rambank[bank][i] = 0xFFFF;
}

void gb_deco146_reset(gb_deco146 *chip)
{
	memset(chip->region_selects, 0, sizeof(chip->region_selects));
	chip->current_rambank = 0;
	chip->latch_address = 0xFFFF;
	chip->latch_data = 0;
	chip->latch_flag = 0;
	chip->soundlatch = 0;
	chip->soundlatch_pending = 0;
	chip->xor_value = 0;
	chip->nand = 0;    /* (MAME: "wizard fire doesn't initialize it") */
}

static uint16_t reorder(uint16_t input, const uint8_t *weights)
{
	uint16_t out = 0;
	for (int i = 0; i < 16; i++)
		if ((input >> i) & 1 && weights[i] != 0xFF)
			out |= (uint16_t)(1u << weights[i]);
	return out;
}

static uint16_t read_getloc(gb_deco146 *chip, uint16_t address, int *location, gb_deco146_port_read ports)
{
	const gb_deco146_port *entry = &gb_deco146_table[(address >> 1) & 0x3FF];
	uint16_t value;
	*location = entry->location;
	switch (entry->location)
	{
	case -1: value = ports(0); break;
	case -2: value = ports(1); break;
	case -3: value = ports(2); break;
	default: value = chip->rambank[chip->current_rambank][(entry->location >> 1) & 0x7F]; break;
	}
	uint16_t result = reorder(value, entry->mapping);
	if (entry->use_xor)
		result ^= chip->xor_value;
	if (entry->use_nand)
		result &= (uint16_t)~chip->nand;
	return result;
}

static uint16_t read_protport(gb_deco146 *chip, uint16_t address, gb_deco146_port_read ports)
{
	/* the last written address read at once: what was written, as it was */
	if (address == chip->latch_address && chip->latch_flag == 1)
	{
		chip->latch_flag = 0;
		return chip->latch_data;
	}
	chip->latch_flag = 0;
	address ^= MAGIC_READ_XOR;    /* (nitrobal: set_use_magic_read_address_xor) */
	int location;
	const uint16_t value = read_getloc(chip, address, &location, ports);
	if (location == BANKSWAP_READ_ADDRESS)
		chip->current_rambank ^= 1;
	return value;
}

static void write_protport(gb_deco146 *chip, uint16_t address, uint16_t data, uint16_t mem_mask,
	gb_deco146_latch_write latch)
{
	chip->latch_address = address;
	chip->latch_data = data;
	chip->latch_flag = 1;
	if ((address & 0xFF) == XOR_PORT)
		COMBINE(chip->xor_value, data, mem_mask);
	else if ((address & 0xFF) == MASK_PORT)
		COMBINE(chip->nand, data, mem_mask);
	else if ((address & 0xFF) == SOUNDLATCH_PORT && latch)
		latch((uint8_t)(data & 0xFF));
	COMBINE(chip->rambank[chip->current_rambank][(address & 0xFF) >> 1], data, mem_mask);
}

uint16_t gb_deco146_read(gb_deco146 *chip, uint16_t address, gb_deco146_port_read ports)
{
	address = external_scramble(address);
	const int upper = (address & 0x7800) >> 11;
	if (upper == CONFIG_REGION)
		return 0;
	for (int i = 0; i < 6; i++)
		if (chip->region_selects[i] == upper)
		{
			if (i == 0)
				return read_protport(chip, address & 0x7FF, ports);
			/* the other chip selects: external connections, nothing on this board */
		}
	return 0;
}

void gb_deco146_write(gb_deco146 *chip, uint16_t address, uint16_t data, uint16_t mem_mask,
	gb_deco146_latch_write latch)
{
	address = external_scramble(address);
	const int upper = (address & 0x7800) >> 11;
	if (upper == CONFIG_REGION)
	{
		const int real = address & 0xF;
		if (real >= 0x2 && real <= 0xC)
			chip->region_selects[(real - 2) / 2] = data & 0xF;
		return;
	}
	for (int i = 0; i < 6; i++)
		if (chip->region_selects[i] == upper && i == 0)
			write_protport(chip, address & 0x7FF, data, mem_mask, latch);
}

uint8_t gb_deco146_soundlatch_read(gb_deco146 *chip)
{
	chip->soundlatch_pending = 0;
	return chip->soundlatch;
}
