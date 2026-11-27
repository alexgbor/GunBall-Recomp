/*
    Name:        deco146.h
    Description: the DECO 146, Data East's protection and I/O chip, as Nitro Ball / Gun Ball's board wires it
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
    After MAME 0.289's src/mame/dataeast/deco146.cpp (BSD-3-Clause; David Haywood, Charles MacDonald) and rohga.cpp's
    nitrobal config: the chip's lower 10 address lines reversed (set_interface_scramble_reverse), the magic read
    address XOR on (0x44A), its ports A, B, C the board's INPUTS, SYSTEM and DSW, its sound latch raising the HuC6280's
    IRQ (input 0).
*/
#ifndef GUNBALL_DECO146_H
#define GUNBALL_DECO146_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* One of the chip's 0x400 read addresses (deco146port_xx): its RAM word's byte offset (or -1, -2, -3: port A, B, C),
   where each input bit goes (0xFF: nowhere), whether the XOR register applies, whether the mask (NAND) does */
typedef struct gb_deco146_port {
	int16_t location;
	uint8_t mapping[16];
	uint8_t use_xor, use_nand;
} gb_deco146_port;

extern const gb_deco146_port gb_deco146_table[0x400];

typedef struct gb_deco146 {
	uint16_t rambank[2][0x80];
	uint8_t current_rambank;
	uint16_t nand, xor_value;
	uint16_t latch_address, latch_data;
	uint8_t latch_flag;
	uint8_t region_selects[6];
	uint8_t soundlatch;
	uint8_t soundlatch_pending;
} gb_deco146;

/* the board's side of the chip: its ports' values as they are read */
typedef uint16_t (*gb_deco146_port_read)(int port);    /* 0: A, 1: B, 2: C */
/* a write of the sound latch (port 0x64): MAME delivers it through scheduler().synchronize(), at once in the
   chip's time; the board takes it from here */
typedef void (*gb_deco146_latch_write)(uint8_t value);

void gb_deco146_start(gb_deco146 *chip);    /* device_start: both RAM banks 0xFFFF */
void gb_deco146_reset(gb_deco146 *chip);    /* device_reset */
/* address: the chip's own address (MAME's deco146_addr: the 68000's offset in the window, already scrambled by the
   board's wiring), even */
uint16_t gb_deco146_read(gb_deco146 *chip, uint16_t address, gb_deco146_port_read ports);
void gb_deco146_write(gb_deco146 *chip, uint16_t address, uint16_t data, uint16_t mem_mask,
	gb_deco146_latch_write latch);
uint8_t gb_deco146_soundlatch_read(gb_deco146 *chip);

#ifdef __cplusplus
}
#endif

#endif
