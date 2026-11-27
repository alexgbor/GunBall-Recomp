/*
    Name:        board.c
    Description: the model of Gun Ball's board as its 68000 sees it: the bus (nitrobal_map), the memories, the DECO
                 146 behind its address wiring, the inputs, the VBLANK and its IRQ 6
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
    After MAME 0.289's src/mame/dataeast/rohga.cpp (BSD-3-Clause, Bryan McPhail): nitrobal_map, ioprot_r/w, irq_ack_w,
    priority_w, buffered_palette_w, palette_dma_w, rohga_base (irq6_line_assert at the VBLANK); deco16ic.cpp's
    vram_r/w and control_w (plain memory and registers); bufsprite.h's copy(). Unmapped reads give 0, as MAME's
    default unmap value. The VBLANK's times are MAME's (screen.cpp, schedule.cpp), worked out in attoseconds.
*/
#include "gunball/board.h"

#include <string.h>

gb_board gb;

#define COMBINE(target, data, mask) ((target) = (uint16_t)(((target) & ~(mask)) | ((data) & (mask))))

/* --- 128-bit arithmetic for MAME's attoseconds ----------------------------------------------------------------- */

typedef struct { uint64_t hi, lo; } u128;

static u128 mul64(uint64_t a, uint64_t b)
{
	const uint64_t a0 = a & 0xFFFFFFFFu, a1 = a >> 32, b0 = b & 0xFFFFFFFFu, b1 = b >> 32;
	const uint64_t p00 = a0 * b0, p01 = a0 * b1, p10 = a1 * b0, p11 = a1 * b1;
	const uint64_t middle = (p00 >> 32) + (p01 & 0xFFFFFFFFu) + (p10 & 0xFFFFFFFFu);
	u128 r;
	r.lo = (middle << 32) | (p00 & 0xFFFFFFFFu);
	r.hi = p11 + (p01 >> 32) + (p10 >> 32) + (middle >> 32);
	return r;
}

static u128 add64(u128 a, uint64_t b)
{
	u128 r = { a.hi, a.lo + b };
	if (r.lo < a.lo)
		r.hi++;
	return r;
}

/* floor(a / d), the quotient fitting 64 bits */
static uint64_t div128(u128 a, uint64_t d)
{
	uint64_t q = 0, rem = 0;
	for (int bit = 127; bit >= 0; bit--)
	{
		const uint64_t next = bit >= 64 ? (a.hi >> (bit - 64)) & 1 : (a.lo >> bit) & 1;
		const int carry = (int)(rem >> 63);
		rem = (rem << 1) | next;
		if (carry || rem >= d)
		{
			rem -= d;
			if (bit < 64)
				q |= 1ull << bit;
		}
	}
	return q;
}

uint64_t gb_vblank_cycle(uint64_t k)
{
	return div128(mul64(k, GB_ATTOS_PER_FRAME), GB_ATTOS_PER_CYCLE);
}

/* the first cycle n with n * cycle >= the VBLANK's end (k * frame + 529 us): screen_device::vblank() is
   machine().time() < m_vblank_end_time, the time of cycle n being n * cycle */
static uint64_t vblank_end_cycle(uint64_t k)
{
	const u128 end = add64(mul64(k, GB_ATTOS_PER_FRAME), GB_ATTOS_VBLANK);
	const uint64_t q = div128(end, GB_ATTOS_PER_CYCLE);
	const u128 back = mul64(q, GB_ATTOS_PER_CYCLE);
	return (back.hi == end.hi && back.lo == end.lo) ? q : q + 1;
}

/* --- power-on, reset ----------------------------------------------------------------------------------------- */

void gb_board_init(const uint8_t *program)
{
	uint64_t (*now)(void) = gb.now;
	void (*latch)(uint8_t, uint64_t) = gb.sound_latch;
	memset(&gb, 0, sizeof(gb));
	gb.now = now;
	gb.sound_latch = latch;
	gb.program = program;
	gb_deco146_start(&gb.deco146);
	gb.inputs = GB_INPUTS_IDLE;
	gb.system = GB_SYSTEM_IDLE;
	gb.dsw = GB_DSW_DEFAULT;
	gb.dsw3 = GB_DSW3_IDLE;
}

void gb_board_reset(void)
{
	gb.priority = 0;                     /* rohga_state::machine_reset */
	gb_deco146_reset(&gb.deco146);
	gb.irq6 = 0;
	gb.frame = 0;
	/* screen_device::device_reset: the VBLANK began at time 0 and lasts 529 us */
	gb.vblank_end_cycle = vblank_end_cycle(0);
}

void gb_vblank_begin(void)
{
	gb.frame++;
	gb.vblank_end_cycle = vblank_end_cycle(gb.frame);
	gb.irq6 = 1;
}

/* --- the DECO 146's side of the board ----------------------------------------------------------------------- */

static uint16_t deco146_ports(int port)
{
	switch (port)
	{
	case 0: return gb.inputs;
	case 1:
	{
		const uint64_t now = gb.now ? gb.now() : 0;
		return (uint16_t)(gb.system | (now < gb.vblank_end_cycle ? GB_SYSTEM_VBLANK : 0));
	}
	default: return gb.dsw;
	}
}

static void deco146_latch(uint8_t value)
{
	gb.deco146.soundlatch = value;
	gb.deco146.soundlatch_pending = 1;
	if (gb.sound_latch)
		gb.sound_latch(value, gb.now ? gb.now() : 0);
}

/* rohga_state::ioprot_r/w: the 68000's offset in the window, its lines 11-13 moved to 15-17 and 14-17 to 11-14,
   masked to 15 bits; in a 0x4000-byte window that leaves its lower 11 bits */
static uint16_t deco146_address(uint32_t address)
{
	const uint32_t real = address & 0x3FFE;
	const uint32_t swapped = (real & 0x7FF) | ((real >> 11) & 7u) << 15 | ((real >> 14) & 15u) << 11;
	return (uint16_t)(swapped & 0x7FFF);
}

/* --- the bus ------------------------------------------------------------------------------------------------ */

static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }

static void store16(uint8_t *p, uint16_t data, uint16_t mem_mask)
{
	if (mem_mask & 0xFF00)
		p[0] = (uint8_t)((p[0] & ~(mem_mask >> 8)) | ((data >> 8) & (mem_mask >> 8)));
	if (mem_mask & 0x00FF)
		p[1] = (uint8_t)((p[1] & ~mem_mask) | (data & mem_mask));
}

/* a byte of the work RAM (stored the other way round: gb_work_ram_at) */
static uint8_t *work_ram_byte(uint32_t address)
{
	return (uint8_t *)gb_work_ram_at(address, 1);
}

/* the place another RAM's address of the bus reaches (big-endian), or NULL */
static uint8_t *ram_at(uint32_t address)
{
	address &= 0xFFFFFE;
	if (address >= 0x200000 && address < 0x210000)
	{
		const uint32_t offset = address & 0xFFFF;
		switch (offset >> 12)
		{
		case 0x0: case 0x1: return &gb.pf1[offset & 0xFFF];             /* 200000-200FFF, mirror 0x1000 */
		case 0x2: return &gb.pf2[offset & 0x7FF];                        /* 202000-2027FF, mirror 0x800 */
		case 0x4: return offset < 0x4800 ? &gb.rowscroll[0][offset & 0x7FF] : NULL;
		case 0x6: return offset < 0x6800 ? &gb.rowscroll[1][offset & 0x7FF] : NULL;
		case 0x8: return &gb.pf3[offset & 0x7FF];
		case 0xA: return &gb.pf4[offset & 0x7FF];
		case 0xC: return offset < 0xC800 ? &gb.rowscroll[2][offset & 0x7FF] : NULL;
		case 0xE: return offset < 0xE800 ? &gb.rowscroll[3][offset & 0x7FF] : NULL;
		default: return NULL;
		}
	}
	if (address >= 0x340000 && address < 0x340800) return &gb.spriteram[0][address & 0x7FF];
	if (address >= 0x360000 && address < 0x360800) return &gb.spriteram[1][address & 0x7FF];
	if (address >= 0x380000 && address < 0x382000) return &gb.paletteram[address & 0x1FFF];
	return NULL;
}

uint16_t gb_read16(uint32_t address, uint16_t mem_mask)
{
	(void)mem_mask;
	address &= 0xFFFFFE;
	if (address < 0x200000)
		return address < GB_PROGRAM_SIZE ? be16(gb.program + address) : 0;
	if (address >= 0xFF4000 && address < 0xFF8000)
		return gb_deco146_read(&gb.deco146, deco146_address(address), deco146_ports);
	if (address == 0x320000)
		return gb.dsw3;
	if (gb_is_work_ram(address))
		return (uint16_t)(*work_ram_byte(address) << 8 | *work_ram_byte(address + 1));
	const uint8_t *p = ram_at(address);
	return p ? be16(p) : 0;
}

/* palette_dma_w: every dirty colour made visible (blue the low byte of its first word, green and red its second's) */
static void palette_dma(void)
{
	for (int i = 0; i < 0x800; i++)
		if (gb.palette_dirty[i])
		{
			gb.palette_dirty[i] = 0;
			const uint8_t *p = &gb.paletteram[i * 4];
			gb.palette[i] = (uint32_t)p[3] << 16 | (uint32_t)p[2] << 8 | p[1];
		}
}

void gb_write16(uint32_t address, uint16_t data, uint16_t mem_mask)
{
	address &= 0xFFFFFE;
	if (address >= 0xFF4000 && address < 0xFF8000)
	{
		gb_deco146_write(&gb.deco146, deco146_address(address), data, mem_mask, deco146_latch);
		return;
	}
	if (address >= 0x300000 && address < 0x300010) { COMBINE(gb.pf12_control[(address >> 1) & 7], data, mem_mask); return; }
	if (address >= 0x310000 && address < 0x310010) { COMBINE(gb.pf34_control[(address >> 1) & 7], data, mem_mask); return; }
	switch (address)
	{
	case 0x320000: gb.priority = data; return;    /* priority_w (no mask: MAME stores the data) */
	case 0x320004: gb.irq6 = 0; return;           /* irq_ack_w */
	case 0x350000: memcpy(gb.spritebuffer[0], gb.spriteram[0], 0x800); return;    /* buffered_spriteram16::copy */
	case 0x370000: memcpy(gb.spritebuffer[1], gb.spriteram[1], 0x800); return;
	case 0x390008: palette_dma(); return;
	default: break;
	}
	if (gb_is_work_ram(address))
	{
		uint8_t *high = work_ram_byte(address), *low = work_ram_byte(address + 1);
		if (mem_mask & 0xFF00)
			*high = (uint8_t)((*high & ~(mem_mask >> 8)) | ((data >> 8) & (mem_mask >> 8)));
		if (mem_mask & 0x00FF)
			*low = (uint8_t)((*low & ~mem_mask) | (data & mem_mask));
		return;
	}
	uint8_t *p = ram_at(address);
	if (!p)
		return;
	store16(p, data, mem_mask);
	if (address >= 0x380000 && address < 0x382000)
		gb.palette_dirty[(address & 0x1FFF) >> 2] = 1;    /* buffered_palette_w: m_dirty_palette[offset / 2] */
}

/* --- the state hash ----------------------------------------------------------------------------------------- */

static const struct { uint32_t start, end; } STATE_RANGES[] = {
	{ 0xFEC000, 0xFF4000 }, { 0xFF8000, 0x1000000 }, { 0x200000, 0x210000 },
	{ 0x340000, 0x340800 }, { 0x360000, 0x360800 }, { 0x380000, 0x382000 },
};

void gb_state_bytes(uint8_t *out)
{
	for (size_t r = 0; r < sizeof(STATE_RANGES) / sizeof(STATE_RANGES[0]); r++)
		for (uint32_t address = STATE_RANGES[r].start; address < STATE_RANGES[r].end; address += 2)
		{
			if (gb_is_work_ram(address))
			{
				*out++ = *work_ram_byte(address);
				*out++ = *work_ram_byte(address + 1);
				continue;
			}
			const uint8_t *p = ram_at(address);
			*out++ = p ? p[0] : 0;
			*out++ = p ? p[1] : 0;
		}
}

static uint32_t fnv1a_state(const uint8_t *bytes)
{
	uint32_t hash = 2166136261u;
	for (uint32_t i = 0; i < GB_STATE_SIZE; i += 4)
	{
		hash ^= (uint32_t)bytes[i] << 24 | (uint32_t)bytes[i + 1] << 16 | (uint32_t)bytes[i + 2] << 8 | bytes[i + 3];
		hash *= 16777619u;
	}
	return hash;
}

uint32_t gb_state_hash(void)
{
	static uint8_t bytes[GB_STATE_SIZE];
	gb_state_bytes(bytes);
	return fnv1a_state(bytes);
}

uint32_t gb_state_hash_no_stack(void)
{
	static uint8_t bytes[GB_STATE_SIZE];
	gb_state_bytes(bytes);
	/* FF8000-FFFFFF starts at offset 0x8000 in GB_STATE_SIZE */
	memset(bytes + 0x8000u + (GB_STACK_BOTTOM - 0xFF8000u), 0, GB_STACK_TOP - GB_STACK_BOTTOM);
	return fnv1a_state(bytes);
}
