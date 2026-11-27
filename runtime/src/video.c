/*
    Name:        video.c
    Description: Gun Ball's video renderer: DECO16IC tilemaps (pf1-pf4, 8x8 & 16x16, rowscroll/colscroll, pf3+pf4
                 combined 8 bpp), dual DECO 52 sprite chips (alt format), 50% alpha blending and priority mixing
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
    After MAME 0.289's src/mame/dataeast/rohga.cpp (BSD-3-Clause, Bryan McPhail): screen_update_nitrobal,
    mixnitroballlayer, charlayout, tilelayout, gfx_rohga, gfx_wizdfire_spr1/2, bank_callback;
    src/mame/dataeast/deco16ic.cpp (BSD-3-Clause, Bryan McPhail): scan_rows, get_tile_info, custom_tilemap_draw,
    deco16_tmap::update, tilemap_12_combine_draw;
    src/mame/shared/decospr.cpp (BSD-3-Clause, Bryan McPhail, David Haywood): draw_sprites (alt format).
*/
#include "gunball/video.h"
#include "gunball/board.h"

#include <stdlib.h>
#include <string.h>

enum {
	CHARS_COUNT    = GB_CHARS_SIZE / 32u,       /* 4096 8x8 tiles */
	TILES1_COUNT   = GB_TILES1_SIZE / 128u,     /* 8192 16x16 tiles */
	TILES2_COUNT   = GB_TILES2_SIZE / 128u,     /* 16384 16x16 tiles */
	SPRITES1_COUNT = GB_SPRITES1_SIZE / 128u,   /* 24576 16x16 tiles */
	SPRITES2_COUNT = GB_SPRITES2_SIZE / 128u    /* 4096 16x16 tiles */
};

static inline uint16_t be16(const uint8_t *p)
{
	return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static inline int sext9(uint16_t v)
{
	return (int)((v & 0x1ffu) ^ 0x100u) - 0x100;
}

/* MAME's alpha_blend_r32 (src/emu/drawgfx.h) with opaque alpha byte for ARGB8888 output */
static inline uint32_t alpha_blend_r32_opaque(uint32_t d, uint32_t s, uint8_t level)
{
	const uint32_t alphas = level;
	const uint32_t alphad = 256u - alphas;
	const uint32_t rb = ((((s & 0x00ff00ffu) * alphas) + ((d & 0x00ff00ffu) * alphad)) >> 8) & 0x00ff00ffu;
	const uint32_t g  = ((((s & 0x0000ff00u) * alphas) + ((d & 0x0000ff00u) * alphad)) >> 8) & 0x0000ff00u;
	return 0xff000000u | rb | g;
}

/* --- GFX planar ROM decoding (rohga.cpp: charlayout, tilelayout) --------------------------------------------- */

/* charlayout: 8x8, 4 bpp, planes { half+8, half, 8, 0 } bits, x { 0..7 }, y { 0..7 * 16 }, stride 16 bytes/half */
static void decode_chars_8x8(const uint8_t *rom, uint32_t rom_size, uint8_t *dst)
{
	const uint32_t half = rom_size >> 1;
	const uint32_t count = half / 16u;
	for (uint32_t t = 0; t < count; t++)
	{
		uint8_t *out = dst + t * 64u;
		for (uint32_t y = 0; y < 8; y++)
		{
			const uint32_t off = t * 16u + y * 2u;
			const uint8_t p3 = rom[off + 0];
			const uint8_t p2 = rom[off + 1];
			const uint8_t p1 = rom[half + off + 0];
			const uint8_t p0 = rom[half + off + 1];
			for (uint32_t x = 0; x < 8; x++)
			{
				const uint32_t sh = 7u - x;
				*out++ = (uint8_t)((((p0 >> sh) & 1u) << 3)
					| (((p1 >> sh) & 1u) << 2)
					| (((p2 >> sh) & 1u) << 1)
					| ((p3 >> sh) & 1u));
			}
		}
	}
}

/* tilelayout: 16x16, 4 bpp, planes { half+8, half, 8, 0 } bits, x { 256..263, 0..7 }, y { 0..15 * 16 }, 64 B/half */
static void decode_tiles_16x16(const uint8_t *rom, uint32_t rom_size, uint8_t *dst)
{
	const uint32_t half = rom_size >> 1;
	const uint32_t count = half / 64u;
	for (uint32_t t = 0; t < count; t++)
	{
		uint8_t *out = dst + t * 256u;
		for (uint32_t y = 0; y < 16; y++)
		{
			/* Left 8 pixels come from byte offset +32 (bit 256); right 8 pixels from +0 */
			for (uint32_t half_x = 0; half_x < 2; half_x++)
			{
				const uint32_t off = t * 64u + y * 2u + (half_x == 0 ? 32u : 0u);
				const uint8_t p3 = rom[off + 0];
				const uint8_t p2 = rom[off + 1];
				const uint8_t p1 = rom[half + off + 0];
				const uint8_t p0 = rom[half + off + 1];
				for (uint32_t x = 0; x < 8; x++)
				{
					const uint32_t sh = 7u - x;
					*out++ = (uint8_t)((((p0 >> sh) & 1u) << 3)
						| (((p1 >> sh) & 1u) << 2)
						| (((p2 >> sh) & 1u) << 1)
						| ((p3 >> sh) & 1u));
				}
			}
		}
	}
}

int gb_video_init(gb_video *v, const gb_gfx_roms *roms)
{
	memset(v, 0, sizeof(*v));
	v->chars    = (uint8_t *)malloc((size_t)CHARS_COUNT * 64u);
	v->tiles1   = (uint8_t *)malloc((size_t)TILES1_COUNT * 256u);
	v->tiles2   = (uint8_t *)malloc((size_t)TILES2_COUNT * 256u);
	v->sprites1 = (uint8_t *)malloc((size_t)SPRITES1_COUNT * 256u);
	v->sprites2 = (uint8_t *)malloc((size_t)SPRITES2_COUNT * 256u);
	if (!v->chars || !v->tiles1 || !v->tiles2 || !v->sprites1 || !v->sprites2)
	{
		gb_video_free(v);
		return -1;
	}

	decode_chars_8x8(roms->chars, GB_CHARS_SIZE, v->chars);
	decode_tiles_16x16(roms->tiles1, GB_TILES1_SIZE, v->tiles1);
	decode_tiles_16x16(roms->tiles2, GB_TILES2_SIZE, v->tiles2);
	decode_tiles_16x16(roms->sprites1, GB_SPRITES1_SIZE, v->sprites1);
	decode_tiles_16x16(roms->sprites2, GB_SPRITES2_SIZE, v->sprites2);
	v->proms = roms->proms;
	v->accuracy = GB_ACCURACY_MAME;
	return 0;
}

void gb_video_free(gb_video *v)
{
	free(v->chars);
	free(v->tiles1);
	free(v->tiles2);
	free(v->sprites1);
	free(v->sprites2);
	memset(v, 0, sizeof(*v));
}

void gb_video_set_accuracy(gb_video *v, gb_accuracy_mode mode)
{
	v->accuracy = mode;
}

/* --- DECO 52 sprite chip (decospr.cpp: alt format, raw sprite bitmap) ---------------------------------------- */

static void draw_sprite_tile(
	uint16_t *spr_bitmap,
	const uint8_t *gfx,
	uint32_t tile_count,
	uint32_t code,
	uint16_t color_shifted,
	int fx, int fy,
	int xpos, int ypos,
	int clip_top, int clip_bottom)
{
	if (xpos <= -16 || xpos >= GB_SCREEN_TOTAL_W)
		return;

	int py0 = 0, py1 = 16;
	if (ypos < clip_top) py0 = clip_top - ypos;
	if (ypos + py1 > clip_bottom + 1) py1 = clip_bottom + 1 - ypos;
	if (py0 >= py1)
		return;

	int px0 = 0, px1 = 16;
	if (xpos < 0) px0 = -xpos;
	if (xpos + px1 > GB_SCREEN_TOTAL_W) px1 = GB_SCREEN_TOTAL_W - xpos;
	if (px0 >= px1)
		return;

	const uint8_t *tile = gfx + ((size_t)(code % tile_count) << 8);
	for (int py = py0; py < py1; py++)
	{
		const int sy = fy ? (15 - py) : py;
		const uint8_t *src = tile + (sy << 4);
		uint16_t *dst = spr_bitmap + (ypos + py) * GB_SCREEN_TOTAL_W + xpos;
		if (!fx)
		{
			for (int px = px0; px < px1; px++)
			{
				const uint8_t pen = src[px];
				if (pen)
					dst[px] = (uint16_t)(color_shifted | pen);
			}
		}
		else
		{
			for (int px = px0; px < px1; px++)
			{
				const uint8_t pen = src[15 - px];
				if (pen)
					dst[px] = (uint16_t)(color_shifted | pen);
			}
		}
	}
}

/* decospr_device::draw_sprites_common (m_alt_format == true, m_sprite_bitmap.valid() == true, m_pri_cb.isnull()) */
static void draw_sprites_chip(
	uint16_t *spr_bitmap,
	const uint8_t *gfx,
	uint32_t tile_count,
	const uint8_t *spriteram,
	int flipscreen,
	uint64_t frame_number,
	int clip_top, int clip_bottom)
{
	memset(spr_bitmap + clip_top * GB_SCREEN_TOTAL_W, 0,
		(size_t)(clip_bottom - clip_top + 1) * GB_SCREEN_TOTAL_W * sizeof(uint16_t));

	for (int offs = 0; offs < 0x400; offs += 4)
	{
		const uint16_t w0 = be16(spriteram + (offs + 0) * 2);
		const uint16_t w1 = be16(spriteram + (offs + 1) * 2);
		const uint16_t w2 = be16(spriteram + (offs + 2) * 2);
		const uint16_t sprite = be16(spriteram + (offs + 3) * 2);

		/* Blink bit 13 (decospr.cpp line 401) */
		if ((w0 & 0x2000u) && (frame_number & 1u))
			continue;

		const uint16_t colour = (uint16_t)((w2 & 0xffu) << 4);
		const int h = (w2 & 0xf000u) >> 12;
		const int w = (w2 & 0x0f00u) >> 8;
		int fx = ((~w0) >> 14) & 1;
		int fy = ((~w0) >> 15) & 1;
		int x, y, mult, mult2;

		if (!flipscreen)
		{
			x = (int)(w1 & 0x01ffu);
			y = (int)(w0 & 0x01ffu);
			if (x > 0x180) x -= 512;
			if (y > 0x180) y -= 512;

			if (fx) { mult = -16; x += 16 * w; } else { mult = 16; x -= 16; }
			if (fy) { mult2 = -16; y += 16 * h; } else { mult2 = 16; y -= 16; }
		}
		else
		{
			fx = fx ? 0 : 1;
			fy = fy ? 0 : 1;

			x = 304 - sext9(w1);
			y = 240 - sext9(w0);
			if (x >= 432) x -= 512;
			if (y >= 384) y -= 512;

			if (fx) { mult = -16; x += 16; } else { mult = 16; x -= 16 * w; }
			if (fy) { mult2 = -16; y += 16; } else { mult2 = 16; y -= 16 * h; }
		}

		for (int xx = 0; xx < w; xx++)
		{
			const int xpos = x + mult * (w - xx);
			for (int yy = 0; yy < h; yy++)
			{
				const uint32_t code = (uint32_t)sprite + (uint32_t)yy + (uint32_t)(h * xx);
				int ypos = y + mult2 * (h - yy);
				if (ypos <= clip_bottom && ypos >= clip_top - 16)
					draw_sprite_tile(spr_bitmap, gfx, tile_count, code, colour, fx, fy, xpos, ypos, clip_top, clip_bottom);
				ypos -= 512; /* wrap-around y (decospr.cpp line 510) */
				if (ypos <= clip_bottom && ypos >= clip_top - 16)
					draw_sprite_tile(spr_bitmap, gfx, tile_count, code, colour, fx, fy, xpos, ypos, clip_top, clip_bottom);
			}
		}
	}
}

/* --- DECO16IC tilemaps (deco16ic.cpp) ------------------------------------------------------------------------ */

typedef struct tilemap_desc {
	const uint8_t *vram;
	const uint8_t *rowscroll;
	const uint8_t *gfx_8x8;
	uint32_t count_8x8;
	uint32_t color_base_8x8;
	const uint8_t *gfx_16x16;
	uint32_t count_16x16;
	uint32_t color_base_16x16;
	int tiles_w;        /* 64 or 32 */
	int tiles_h;        /* 32 */
	uint32_t col_bank;
	uint32_t col_mask;
	uint16_t scrollx;
	uint16_t scrolly;
	uint8_t control0;
	uint8_t control1;
	uint8_t bankval;
} tilemap_desc;

/* Samples a single pixel from a DECO16IC tilemap (returns pen in *out_pen and palette index in return value) */
static inline uint16_t sample_tilemap_16x16(const tilemap_desc *t, int sx, int sy, uint8_t *out_pen)
{
	const int tx = sx >> 4;
	const int ty = sy >> 4;
	/* deco16ic_device::scan_rows */
	const int index = (tx & 0x1f) + ((ty & 0x1f) << 5) + ((tx & 0x20) << 5) + ((ty & 0x20) << 6);
	const uint16_t raw = be16(t->vram + index * 2);
	uint32_t colour = (raw >> 12) & 0xfu;
	int px = sx & 15;
	int py = sy & 15;

	if (raw & 0x8000u)
	{
		if (t->control1 & 0x01u) { px = 15 - px; colour &= 0x7u; }
		if (t->control1 & 0x02u) { py = 15 - py; colour &= 0x7u; }
	}

	const uint32_t bank = (uint32_t)(t->bankval & 0x30u) << 8; /* rohga_state::bank_callback */
	const uint32_t code = ((uint32_t)(raw & 0x0fffu) + bank) % t->count_16x16;
	const uint8_t pen = t->gfx_16x16[((size_t)code << 8) + (py << 4) + px];
	*out_pen = pen;
	return (uint16_t)(t->color_base_16x16 + (((colour & t->col_mask) + t->col_bank) << 4) + pen);
}

static inline uint16_t sample_tilemap_8x8(const tilemap_desc *t, int sx, int sy, uint8_t *out_pen)
{
	const int tx = sx >> 3;
	const int ty = sy >> 3;
	/* TILEMAP_SCAN_ROWS */
	const int index = ty * t->tiles_w + tx;
	const uint16_t raw = be16(t->vram + index * 2);
	uint32_t colour = (raw >> 12) & 0xfu;
	int px = sx & 7;
	int py = sy & 7;

	if (raw & 0x8000u)
	{
		if (t->control1 & 0x01u) { px = 7 - px; colour &= 0x7u; }
		if (t->control1 & 0x02u) { py = 7 - py; colour &= 0x7u; }
	}

	const uint32_t bank = (uint32_t)(t->bankval & 0x30u) << 8;
	const uint32_t code = ((uint32_t)(raw & 0x0fffu) + bank) % t->count_8x8;
	const uint8_t pen = t->gfx_8x8[((size_t)code << 6) + (py << 3) + px];
	*out_pen = pen;
	return (uint16_t)(t->color_base_8x8 + (((colour & t->col_mask) + t->col_bank) << 4) + pen);
}

/* Draws a single DECO16IC layer (pf1 or pf2) matching deco16ic_device::tilemap_1/2_draw */
static void draw_tilemap_single(
	const tilemap_desc *t,
	uint32_t *framebuffer,
	uint8_t *priority_bitmap,
	int flipscreen,
	uint8_t priority,
	int clip_top, int clip_bottom)
{
	/* Playfield disable (deco16ic.cpp: BIT(control0, 7)) */
	if ((t->control0 & 0x80u) == 0)
		return;

	const int is_8x8 = (t->control1 & 0x80u) != 0;
	const int map_w = t->tiles_w << (is_8x8 ? 3 : 4);
	const int map_h = t->tiles_h << (is_8x8 ? 3 : 4);
	const int w_mask = map_w - 1;
	const int h_mask = map_h - 1;
	const uint8_t scroll_mode = t->control1 & 0x60u;

	if (scroll_mode == 0x60u)
	{
		/* Simultaneous row & column scroll -> deco16ic_device::custom_tilemap_draw (note: MAME does not flip) */
		const int row_type = 1 << ((t->control0 >> 3) & 0xfu);
		const int col_type = 8 << (t->control0 & 7u);
		int src_y = (t->scrolly + clip_top) & h_mask;

		for (int y = clip_top; y <= clip_bottom; y++)
		{
			int src_x = t->scrollx;
			if (t->rowscroll)
				src_x += be16(t->rowscroll + (src_y / row_type) * 2);
			src_x &= w_mask;

			uint32_t *dst = framebuffer + (y - GB_VIS_TOP) * GB_SCREEN_WIDTH;
			uint8_t *pri = priority_bitmap + y * GB_SCREEN_TOTAL_W;

			for (int x = 0; x < GB_SCREEN_WIDTH; x++)
			{
				const int col_off = t->rowscroll
					? (int)be16(t->rowscroll + (0x200 + ((src_x & 0x1ff) / col_type)) * 2) : 0;
				const int sy = (src_y + col_off) & h_mask;
				/* MAME's tilemap_t::pixmap() is pre-flipped when TILEMAP_FLIPX|TILEMAP_FLIPY is active */
				const int ux = flipscreen ? (w_mask - src_x) : src_x;
				const int uy = flipscreen ? (h_mask - sy) : sy;
				uint8_t pen;
				const uint16_t pal_idx = is_8x8
					? sample_tilemap_8x8(t, ux, uy, &pen)
					: sample_tilemap_16x16(t, ux, uy, &pen);
				if (pen)
				{
					dst[x] = 0xff000000u | gb.palette[pal_idx];
					if (priority)
						pri[x] |= priority;
				}
				src_x = (src_x + 1) & w_mask;
			}
			src_y = (src_y + 1) & h_mask;
		}
		return;
	}

	/* Standard MAME tilemap_t path (rowscroll, colscroll, or plain scroll, with optional flipscreen) */
	int row_shift = 0, numrows = 1;
	int col_width = map_w, col_mask = 0;

	if (scroll_mode == 0x40u && t->rowscroll)
	{
		static const int ROWS_TABLE[9] = { 512, 256, 128, 64, 32, 16, 8, 4, 2 };
		const int style = (t->control0 >> 3) & 0xfu;
		int rows = (style <= 8) ? ROWS_TABLE[style] : 1;
		if (is_8x8)
			rows >>= 1; /* nitrobal has no DECO_32x64 tilemaps */
		if (rows > map_h)
			rows = map_h;
		if (rows < 1)
			rows = 1;
		numrows = rows;
		const int row_h = map_h / numrows;
		row_shift = 0;
		while ((1 << row_shift) < row_h)
			row_shift++;
	}
	else if (scroll_mode == 0x20u && t->rowscroll)
	{
		col_mask = (0x40 >> (t->control0 & 7u)) - 1;
		if (col_mask < 0)
			col_mask = 0;
		int cols_px = (8 << (t->control0 & 7u)) & 0x3ff;
		if (!cols_px)
			cols_px = 1024;
		int cols = 1024 / cols_px;
		if (is_8x8)
			cols >>= 1;
		if (cols < 1)
			cols = 1;
		col_width = map_w / cols;
		if (col_width < 1)
			col_width = 1;
	}

	for (int y = clip_top; y <= clip_bottom; y++)
	{
		/* MAME tilemap_t with TILEMAP_FLIPX|TILEMAP_FLIPY mirrors around screen (320 x 256) */
		const int screen_y = flipscreen ? (GB_SCREEN_TOTAL_H - 1 - y) : y;
		const int base_sy = (screen_y + t->scrolly) & h_mask;

		int row_sx = t->scrollx;
		if (scroll_mode == 0x40u && t->rowscroll)
		{
			const int row_idx = base_sy >> row_shift;
			row_sx += be16(t->rowscroll + row_idx * 2);
		}

		uint32_t *dst = framebuffer + (y - GB_VIS_TOP) * GB_SCREEN_WIDTH;
		uint8_t *pri = priority_bitmap + y * GB_SCREEN_TOTAL_W;

		for (int x = 0; x < GB_SCREEN_WIDTH; x++)
		{
			const int screen_x = flipscreen ? (GB_SCREEN_TOTAL_W - 1 - x) : x;
			const int sx = (screen_x + row_sx) & w_mask;
			int sy = base_sy;
			if (scroll_mode == 0x20u && t->rowscroll)
			{
				const int col_idx = (sx / col_width) & col_mask;
				sy = (screen_y + t->scrolly + be16(t->rowscroll + (col_idx + 0x200) * 2)) & h_mask;
			}

			uint8_t pen;
			const uint16_t pal_idx = is_8x8
				? sample_tilemap_8x8(t, sx, sy, &pen)
				: sample_tilemap_16x16(t, sx, sy, &pen);
			if (pen)
			{
				dst[x] = 0xff000000u | gb.palette[pal_idx];
				if (priority)
					pri[x] |= priority;
			}
		}
	}
}

/* deco16ic_device::tilemap_12_combine_draw: combines pf3 (low 4 bits) and pf4 (high 4 bits) into 8 bpp */
static void draw_tilemap_pf34_combine(
	const tilemap_desc *pf3,
	const tilemap_desc *pf4,
	uint32_t *framebuffer,
	int flipscreen,
	int clip_top, int clip_bottom)
{
	/* tilemap_12_combine_draw passes nullptr for 8x8 tilemaps: if BIT(control1, 7) is set, nothing is drawn */
	if (pf3->control1 & 0x80u)
		return;
	if ((pf3->control0 & 0x80u) == 0)
		return;

	const int w_mask = (pf3->tiles_w << 4) - 1; /* 511 */
	const int h_mask = (pf3->tiles_h << 4) - 1; /* 511 */
	const int row_type = 1 << ((pf3->control0 >> 3) & 0xfu);
	const int col_type = 8 << (pf3->control0 & 7u);
	const int use_row = pf3->rowscroll && (pf3->control1 & 0x40u);
	const int use_col = pf3->rowscroll && (pf3->control1 & 0x20u);

	int src_y = (pf3->scrolly + clip_top) & h_mask;
	for (int y = clip_top; y <= clip_bottom; y++)
	{
		int src_x = pf3->scrollx;
		if (use_row)
			src_x += be16(pf3->rowscroll + (src_y / row_type) * 2);
		src_x &= w_mask;

		uint32_t *dst = framebuffer + (y - GB_VIS_TOP) * GB_SCREEN_WIDTH;
		for (int x = 0; x < GB_SCREEN_WIDTH; x++)
		{
			const int col_off = use_col
				? (int)be16(pf3->rowscroll + (0x200 + ((src_x & 0x1ff) / col_type)) * 2) : 0;
			const int sy = (src_y + col_off) & h_mask;
			/* MAME's tilemap_t::pixmap() is pre-flipped when TILEMAP_FLIPX|TILEMAP_FLIPY is active */
			const int ux = flipscreen ? (w_mask - src_x) : src_x;
			const int uy = flipscreen ? (h_mask - sy) : sy;

			uint8_t pen3, pen4;
			uint16_t p = sample_tilemap_16x16(pf3, ux, uy, &pen3);
			const uint16_t p2 = sample_tilemap_16x16(pf4, ux, uy, &pen4);
			/* combine_mask = 0xf, combine_shift = 4 (deco16ic.cpp line 866) */
			p |= (uint16_t)((p2 & 0x0fu) << 4);
			dst[x] = 0xff000000u | gb.palette[p];

			src_x = (src_x + 1) & w_mask;
		}
		src_y = (src_y + 1) & h_mask;
	}
}

/* --- Sprite mixing (rohga.cpp: mixnitroballlayer) ------------------------------------------------------------ */

static void mix_sprites_mame(
	const gb_video *v,
	uint32_t *framebuffer,
	int clip_top, int clip_bottom)
{
	static const int PRI1_MODE_00[8] = { 0x200, 0x020, 0x008, 0x002, 0x100, 0x040, 0x004, 0x001 };
	static const int PRI1_MODE_20[8] = { 0x080, 0x004, 0x002, 0x001, 0x100, 0x020, 0x008, 0x200 };

	const int *pri1_table = (gb.priority == 0x20u) ? PRI1_MODE_20 : PRI1_MODE_00;
	const int pri2 = (gb.priority == 0x20u) ? 0x010 : 0x080;

	for (int y = clip_top; y <= clip_bottom; y++)
	{
		const uint16_t *srcline1 = v->sprite_bitmap[0] + y * GB_SCREEN_TOTAL_W;
		const uint16_t *srcline2 = v->sprite_bitmap[1] + y * GB_SCREEN_TOTAL_W;
		const uint8_t *srcpri    = v->priority_bitmap  + y * GB_SCREEN_TOTAL_W;
		uint32_t *dstline        = framebuffer + (y - GB_VIS_TOP) * GB_SCREEN_WIDTH;

		for (int x = 0; x < GB_SCREEN_WIDTH; x++)
		{
			const uint16_t pix1 = srcline1[x];
			const uint16_t pix2 = srcline2[x];
			const int pri1 = pri1_table[(pix1 >> 9) & 7u];
			const int bgpri = srcpri[x];

			int drawn1 = 0;
			if (pix1 & 0x0fu)
			{
				if (pri1 > bgpri)
				{
					dstline[x] = 0xff000000u | gb.palette[(pix1 & 0x1ffu) + 0x400u];
					drawn1 = 1;
				}
			}

			if (pix2 & 0x0fu)
			{
				if (pri2 > bgpri)
				{
					if (!drawn1 || pri2 > pri1)
					{
						const uint32_t col = 0xff000000u | gb.palette[(pix2 & 0x0ffu) + 0x600u];
						if (pix2 & 0x100u)
							dstline[x] = alpha_blend_r32_opaque(dstline[x], col, 0x80u);
						else
							dstline[x] = col;
					}
				}
			}
		}
	}
}

/* --- Board mode: hardware priority PROM jn-00.17l (MB7116, 1024 x 4-bit) ------------------------------------- */
/*
 * Decoded from jn-00.17l (verified analytically against 1022/1024 entries; 2 entries 0x166/0x167 suppress SPR2 alpha
 * over SPR1 pri 3 in mode 0, reproduced verbatim by direct PROM lookup):
 *   A9    = (gb.priority >> 5) & 1   (0: SPR2 over PF2; 1: PF2 over SPR2)
 *   A8    = (pix2 & 0x100) != 0      (alpha enable: SPR2 alpha bit)
 *   A7    = 0                        (alpha target: 0 = SPR2 alpha; 1 = PF3 alpha, unused in combined 8 bpp PF3+4)
 *   A6    = (pf2_rgb == 0)           (/PF2_opaque: 0 = opaque, 1 = transparent)
 *   A5    = 0                        (/PF3_opaque: 0 = combined 8 bpp PF3+4 background always opaque on bank 2)
 *   A4    = ((pix2 & 0x0f) == 0)     (/SPR2_opaque: 0 = opaque, 1 = transparent)
 *   A3    = ((pix1 & 0x0f) == 0)     (/SPR1_opaque: 0 = opaque, 1 = transparent)
 *   A2:A1 = (pix1 >> 9) & 3          (SPR1 2-bit priority 0..3: 0=top .. 3=bottom)
 *   A0    = (pix1 >> 8) & 1          (SPR1 palette bank: 0 -> bank 4 [0x400], 1 -> bank 5 [0x500])
 *
 * Output D2..D0 selects the base palette bank / layer (1=PF2, 2=PF3+4, 3=fallback, 4/5=SPR1, 6=SPR2 solid);
 * D3 (0x8) blends SPR2 at 50% (0x80) over the base source selected by D2..D0.
 * PF1 (bank 0, 0x000..0x0FF) is always drawn on top after the PROM mux.
 */
static void mix_board_prom(
	const gb_video *v,
	uint32_t *framebuffer,
	int clip_top, int clip_bottom)
{
	const unsigned a9 = (gb.priority & 0x20u) ? 0x200u : 0u;

	for (int y = clip_top; y <= clip_bottom; y++)
	{
		const uint16_t *srcline1 = v->sprite_bitmap[0] + y * GB_SCREEN_TOTAL_W;
		const uint16_t *srcline2 = v->sprite_bitmap[1] + y * GB_SCREEN_TOTAL_W;
		const uint32_t *pf2line  = v->pf2_bitmap + (y - GB_VIS_TOP) * GB_SCREEN_WIDTH;
		uint32_t *dstline        = framebuffer + (y - GB_VIS_TOP) * GB_SCREEN_WIDTH;

		for (int x = 0; x < GB_SCREEN_WIDTH; x++)
		{
			const uint32_t pf34_col = dstline[x];
			const uint32_t pf2_col  = pf2line[x];
			const uint16_t pix1     = srcline1[x];
			const uint16_t pix2     = srcline2[x];

			const unsigned a8 = (pix2 & 0x100u) ? 0x100u : 0u;
			const unsigned a6 = (pf2_col == 0u) ? 0x040u : 0u;
			const unsigned a4 = ((pix2 & 0x0fu) == 0u) ? 0x010u : 0u;
			const unsigned a3 = ((pix1 & 0x0fu) == 0u) ? 0x008u : 0u;
			const unsigned a210 = (unsigned)((pix1 >> 8) & 7u);

			const uint8_t sel = v->proms[a9 | a8 | a6 | a4 | a3 | a210] & 0x0fu;
			uint32_t out;
			switch (sel & 7u)
			{
			case 1:  out = pf2_col; break;
			case 4:
			case 5:  out = 0xff000000u | gb.palette[(pix1 & 0x1ffu) + 0x400u]; break;
			case 6:  out = 0xff000000u | gb.palette[(pix2 & 0x0ffu) + 0x600u]; break;
			default: out = pf34_col; break;
			}
			if (sel & 8u)
			{
				const uint32_t s2 = 0xff000000u | gb.palette[(pix2 & 0x0ffu) + 0x600u];
				out = alpha_blend_r32_opaque(out, s2, 0x80u);
			}
			dstline[x] = out;
		}
	}
}

/* --- Full frame render (rohga.cpp: screen_update_nitrobal) --------------------------------------------------- */

void gb_video_render_lines(gb_video *v, uint32_t *framebuffer, uint64_t frame_number, int y_top, int y_bottom)
{
	if (y_top < GB_VIS_TOP) y_top = GB_VIS_TOP;
	if (y_bottom > GB_VIS_BOTTOM) y_bottom = GB_VIS_BOTTOM;
	if (y_top > y_bottom)
		return;

	const int flip = (gb.pf12_control[0] & 0x80u) != 0;

	/* Draw both sprite chips to temp bitmaps (rohga.cpp lines 579-580) */
	draw_sprites_chip(v->sprite_bitmap[1], v->sprites2, SPRITES2_COUNT, gb.spritebuffer[1],
		flip, frame_number, y_top, y_bottom);
	draw_sprites_chip(v->sprite_bitmap[0], v->sprites1, SPRITES1_COUNT, gb.spritebuffer[0],
		flip, frame_number, y_top, y_bottom);

	/* Fill background with palette[512] and clear priority bitmap (rohga.cpp lines 587-588) */
	const uint32_t bg = 0xff000000u | gb.palette[512];
	for (int y = y_top; y <= y_bottom; y++)
	{
		uint32_t *dst = framebuffer + (y - GB_VIS_TOP) * GB_SCREEN_WIDTH;
		for (int x = 0; x < GB_SCREEN_WIDTH; x++)
			dst[x] = bg;
	}
	memset(v->priority_bitmap + y_top * GB_SCREEN_TOTAL_W, 0,
		(size_t)(y_bottom - y_top + 1) * GB_SCREEN_TOTAL_W);

	/* Build tilemap descriptors from current DECO16IC control registers */
	const tilemap_desc pf1 = {
		gb.pf1, gb.rowscroll[0],
		v->chars, CHARS_COUNT, 0u,
		v->tiles1, TILES1_COUNT, 0u,
		64, 32, 0x00u, 0x0fu,
		gb.pf12_control[1], gb.pf12_control[2],
		(uint8_t)(gb.pf12_control[5] & 0xffu),
		(uint8_t)(gb.pf12_control[6] & 0xffu),
		(uint8_t)(gb.pf12_control[7] & 0xffu)
	};
	const tilemap_desc pf2 = {
		gb.pf2, gb.rowscroll[1],
		v->chars, CHARS_COUNT, 0u,
		v->tiles1, TILES1_COUNT, 0u,
		32, 32, 0x10u, 0x0fu,
		gb.pf12_control[3], gb.pf12_control[4],
		(uint8_t)(gb.pf12_control[5] >> 8),
		(uint8_t)(gb.pf12_control[6] >> 8),
		(uint8_t)(gb.pf12_control[7] >> 8)
	};
	const tilemap_desc pf3 = {
		gb.pf3, gb.rowscroll[2],
		v->chars, CHARS_COUNT, 0u,
		v->tiles2, TILES2_COUNT, 512u,
		32, 32, 0x00u, 0x00u,
		gb.pf34_control[1], gb.pf34_control[2],
		(uint8_t)(gb.pf34_control[5] & 0xffu),
		(uint8_t)(gb.pf34_control[6] & 0xffu),
		(uint8_t)(gb.pf34_control[7] & 0xffu)
	};
	const tilemap_desc pf4 = {
		gb.pf4, gb.rowscroll[3],
		v->chars, CHARS_COUNT, 0u,
		v->tiles2, TILES2_COUNT, 512u,
		32, 32, 0x00u, 0x00u,
		gb.pf34_control[3], gb.pf34_control[4],
		(uint8_t)(gb.pf34_control[5] >> 8),
		(uint8_t)(gb.pf34_control[6] >> 8),
		(uint8_t)(gb.pf34_control[7] >> 8)
	};

	/* 1. pf3 + pf4 combined 8 bpp background (rohga.cpp line 591) */
	draw_tilemap_pf34_combine(&pf3, &pf4, framebuffer, flip, y_top, y_bottom);

	if (v->accuracy == GB_ACCURACY_BOARD && v->proms)
	{
		/* Board mode: render PF2 separately (0 = transparent) and mix PF2, PF3+4, SPR1, SPR2 via jn-00.17l */
		memset(v->pf2_bitmap + (y_top - GB_VIS_TOP) * GB_SCREEN_WIDTH, 0,
			(size_t)(y_bottom - y_top + 1) * GB_SCREEN_WIDTH * sizeof(uint32_t));
		draw_tilemap_single(&pf2, v->pf2_bitmap, v->priority_bitmap, flip, 0u, y_top, y_bottom);
		mix_board_prom(v, framebuffer, y_top, y_bottom);
	}
	else
	{
		/* MAME 0.289 mode: pf2 with priority tag 0x08 or 0x40 + mixnitroballlayer (rohga.cpp lines 593-605) */
		const uint8_t pf2_pri = (gb.priority == 0x20u) ? 0x40u : 0x08u;
		draw_tilemap_single(&pf2, framebuffer, v->priority_bitmap, flip, pf2_pri, y_top, y_bottom);
		mix_sprites_mame(v, framebuffer, y_top, y_bottom);
	}

	/* 4. pf1 foreground text/HUD layer on top (rohga.cpp line 607) */
	draw_tilemap_single(&pf1, framebuffer, v->priority_bitmap, flip, 0u, y_top, y_bottom);
}

void gb_video_render(gb_video *v, uint32_t *framebuffer, uint64_t frame_number)
{
	gb_video_render_lines(v, framebuffer, frame_number, GB_VIS_TOP, GB_VIS_BOTTOM);
}

int gb_video_char_pen(const gb_video *v, uint8_t ch, int x, int y)
{
	if (!v || !v->chars || (unsigned)x >= 8u || (unsigned)y >= 8u)
		return 0;
	/* ROM chars are stored for a ROT270 vertical monitor: reading (col=x, row=7-y) rotates 270 deg CCW upright. */
	return (int)v->chars[(uint32_t)ch * 64u + (uint32_t)x * 8u + (uint32_t)(7 - y)];
}
