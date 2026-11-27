/*
    Name:        video.h
    Description: Gun Ball's video hardware: two DECO16IC tilemap chips (pf1 8x8/16x16, pf2 16x16, pf3+pf4 combined
                 8 bpp), two DECO 52 sprite chips (alt format, chip 2 alpha-blended at 50%), 2048-colour RGB888
                 palette and priority mixing
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
    After MAME 0.289's src/mame/dataeast/rohga.cpp (BSD-3-Clause, Bryan McPhail): screen_update_nitrobal,
    mixnitroballlayer, charlayout, tilelayout, gfx_rohga, gfx_wizdfire_spr1/2, bank_callback;
    src/mame/dataeast/deco16ic.cpp (BSD-3-Clause, Bryan McPhail): scan_rows, get_tile_info, custom_tilemap_draw,
    deco16_tmap::update, tilemap_12_combine_draw;
    src/mame/shared/decospr.cpp (BSD-3-Clause, Bryan McPhail, David Haywood): draw_sprites (alt format).
*/
#ifndef GUNBALL_VIDEO_H
#define GUNBALL_VIDEO_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Screen geometry (rohga.cpp: set_size(40*8, 32*8), set_visarea(0*8, 40*8-1, 1*8, 31*8-1)) */
#define GB_SCREEN_TOTAL_W 320
#define GB_SCREEN_TOTAL_H 256
#define GB_SCREEN_WIDTH   320
#define GB_SCREEN_HEIGHT  240
#define GB_VIS_TOP        8
#define GB_VIS_BOTTOM     247

/* Expected region byte sizes (rohga.cpp: ROM_START(gunball)) */
#define GB_CHARS_SIZE     0x020000u
#define GB_TILES1_SIZE    0x100000u
#define GB_TILES2_SIZE    0x200000u
#define GB_SPRITES1_SIZE  0x300000u
#define GB_SPRITES2_SIZE  0x080000u
#define GB_PROMS_SIZE     0x000400u

/* Two switchable accuracy modes (AGENTS.md rule 5) */
typedef enum gb_accuracy_mode {
	GB_ACCURACY_MAME = 0,    /* MAME 0.289 exact (rohga.cpp mixnitroballlayer) */
	GB_ACCURACY_BOARD = 1    /* Real PCB mode (reserved for jn-00.17l priority PROM fixes) */
} gb_accuracy_mode;

/* Decrypted/raw ROM regions needed to decode Gun Ball's graphics */
typedef struct gb_gfx_roms {
	const uint8_t *chars;      /* GB_CHARS_SIZE bytes, decrypted (deco56) */
	const uint8_t *tiles1;     /* GB_TILES1_SIZE bytes, decrypted (deco56) */
	const uint8_t *tiles2;     /* GB_TILES2_SIZE bytes, decrypted (deco74) */
	const uint8_t *sprites1;   /* GB_SPRITES1_SIZE bytes */
	const uint8_t *sprites2;   /* GB_SPRITES2_SIZE bytes */
	const uint8_t *proms;      /* GB_PROMS_SIZE bytes (jn-00.17l), optional */
} gb_gfx_roms;

typedef struct gb_video {
	/* Pre-decoded 4 bpp pixel arrays (1 byte per pixel, values 0..15) */
	uint8_t *chars;       /* 4096 * 8 * 8 */
	uint8_t *tiles1;      /* 8192 * 16 * 16 */
	uint8_t *tiles2;      /* 16384 * 16 * 16 */
	uint8_t *sprites1;    /* 24576 * 16 * 16 */
	uint8_t *sprites2;    /* 4096 * 16 * 16 */

	const uint8_t *proms; /* optional jn-00.17l (not owned) */

	/* Scratch bitmaps (320 x 256, matching MAME's registered screen bitmaps) */
	uint16_t sprite_bitmap[2][GB_SCREEN_TOTAL_W * GB_SCREEN_TOTAL_H];
	uint8_t priority_bitmap[GB_SCREEN_TOTAL_W * GB_SCREEN_TOTAL_H];
	uint32_t pf2_bitmap[GB_SCREEN_WIDTH * GB_SCREEN_HEIGHT]; /* Board mode: separate PF2 layer (0 = transparent) */

	gb_accuracy_mode accuracy;
} gb_video;

/* Decodes the 5 graphics regions into v. Returns 0 on success, -1 on allocation failure. */
int gb_video_init(gb_video *v, const gb_gfx_roms *roms);
void gb_video_free(gb_video *v);
void gb_video_set_accuracy(gb_video *v, gb_accuracy_mode mode);

/* Renders the visible screen (320 x 240, scanlines 8..247) from the current gb board state into framebuffer
   (320 * 240 uint32_t pixels, 0xFFRRGGBB: little-endian B, G, R, 0xFF).
   frame_number is MAME's screen().frame_number() (used for alt-format sprite blink bit 13). */
void gb_video_render(gb_video *v, uint32_t *framebuffer, uint64_t frame_number);

/* Renders scanlines [y_top, y_bottom] (clamped to [GB_VIS_TOP, GB_VIS_BOTTOM]) into framebuffer. */
void gb_video_render_lines(gb_video *v, uint32_t *framebuffer, uint64_t frame_number, int y_top, int y_bottom);

/* Returns the 4 bpp pen (0..15; 0 transparent, 15 glyph body, 6 drop shadow) of ASCII tile 'ch' (0x20..0x7F)
   at upright horizontal coordinates (x, y) in [0..7] (rotated 270 deg CCW from the vertical ROM layout). */
int gb_video_char_pen(const gb_video *v, uint8_t ch, int x, int y);

#ifdef __cplusplus
}
#endif

#endif
