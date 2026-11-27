/*
    Name:        hud.c
    Description: side HUD gadgets rendered in Gun Ball's 8x8 ROM font (hud.h)
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
    After Makaimura Recomp's ports/sdl2/hud.c (BSD-3-Clause), designed for Gun Ball's 3-player vertical layout.
*/
#include "hud.h"
#include "speedrun.h"

#include "gunball/board.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

static const uint32_t COL_WHITE   = 0xffF4F6FAu;
static const uint32_t COL_YELLOW  = 0xffF8D040u;
static const uint32_t COL_CYAN    = 0xff50E0F8u;
static const uint32_t COL_RED     = 0xffF85868u;
static const uint32_t COL_ORANGE  = 0xffFFA040u;
static const uint32_t COL_GREY    = 0xff8C9AB8u;
static const uint32_t COL_GREEN   = 0xff5CE078u;
static const uint32_t COL_BG      = 0xff060912u;
static const uint32_t COL_CARD    = 0xff0B1022u;
static const uint32_t COL_HDR     = 0xff131D3Bu;
static const uint32_t COL_FRAME   = 0xff34466Eu;
static const uint32_t COL_SHADOW  = 0xff04060Eu;
static const uint32_t COL_LIT     = 0xffF8D040u;
static const uint32_t COL_UNLIT   = 0xff252E48u;

#define TITLE_H 22
#define PAD     8
#define LINE    13
#define GAP     8

static uint8_t read_wram8(uint32_t addr)
{
	if (!gb_is_work_ram(addr))
		return 0;
	return *(const uint8_t *)gb_work_ram_at(addr, 1u);
}

static uint16_t read_wram16_be(uint32_t addr)
{
	return (uint16_t)(((uint16_t)read_wram8(addr) << 8) | read_wram8(addr + 1u));
}

bool hud_is_playing(void)
{
	/* game_in_progress (0xFEC54A) is nonzero across all 5 gameplay stages; attract_demo_active (0xFF9DDE) is 0. */
	return read_wram16_be(0xFEC54Au) != 0 && read_wram16_be(0xFF9DDEu) == 0;
}

static void put_char(const gb_video *v, uint32_t *pixels, int x0, int y0, char c, uint32_t colour)
{
	const unsigned char uc = (unsigned char)toupper((unsigned char)c);
	if (uc <= ' ' || uc > 0x7fu)
		return;
	for (int y = 0; y < 8; y++)
	{
		const int py = y0 + y;
		if ((unsigned)py >= (unsigned)HUD_H) continue;
		for (int x = 0; x < 8; x++)
		{
			const int px = x0 + x;
			if ((unsigned)px >= (unsigned)HUD_W) continue;
			const int pen = gb_video_char_pen(v, uc, x, y);
			if (pen == 0)
				continue;
			/* pen 15 = bright glyph face; pen 6 = Data East drop shadow */
			pixels[py * HUD_W + px] = (pen == 15) ? colour : COL_SHADOW;
		}
	}
}

static void text_at(const gb_video *v, uint32_t *pixels, int x, int y, const char *s, uint32_t colour)
{
	for (; *s && x < HUD_W; s++, x += 8)
		put_char(v, pixels, x, y, *s, colour);
}

static void text(const gb_video *v, uint32_t *pixels, int y, const char *s, uint32_t colour)
{
	text_at(v, pixels, PAD, y, s, colour);
}

static void right_text(const gb_video *v, uint32_t *pixels, int y, const char *s, uint32_t colour)
{
	text_at(v, pixels, HUD_W - PAD - 8 * (int)strlen(s), y, s, colour);
}

static void put_char_2x(const gb_video *v, uint32_t *pixels, int x0, int y0, char c, uint32_t colour)
{
	const unsigned char uc = (unsigned char)toupper((unsigned char)c);
	if (uc <= ' ' || uc > 0x7fu)
		return;
	for (int y = 0; y < 8; y++)
	{
		for (int x = 0; x < 8; x++)
		{
			const int pen = gb_video_char_pen(v, uc, x, y);
			if (pen == 0)
				continue;
			const uint32_t col = (pen == 15) ? colour : COL_SHADOW;
			for (int dy = 0; dy < 2; dy++)
			{
				const int py = y0 + y * 2 + dy;
				if ((unsigned)py >= (unsigned)HUD_H) continue;
				for (int dx = 0; dx < 2; dx++)
				{
					const int px = x0 + x * 2 + dx;
					if ((unsigned)px < (unsigned)HUD_W)
						pixels[py * HUD_W + px] = col;
				}
			}
		}
	}
}

static void center_text_2x(const gb_video *v, uint32_t *pixels, int y, const char *s, uint32_t colour)
{
	const int len = (int)strlen(s);
	if (len * 16 <= HUD_W - 2 * PAD)
	{
		int x = (HUD_W - len * 16) / 2;
		for (int i = 0; i < len; i++, x += 16)
			put_char_2x(v, pixels, x, y, s[i], colour);
	}
	else
	{
		const int x = (HUD_W - len * 8) / 2;
		text_at(v, pixels, x > PAD ? x : PAD, y + 4, s, colour);
	}
}

static void box(uint32_t *pixels, int x0, int y0, int w, int h, uint32_t colour)
{
	for (int y = y0; y < y0 + h; y++)
	{
		if ((unsigned)y >= (unsigned)HUD_H) continue;
		for (int x = x0; x < x0 + w; x++)
			if ((unsigned)x < (unsigned)HUD_W)
				pixels[y * HUD_W + x] = colour;
	}
}

static void section(const gb_video *v, uint32_t *p, int y, int h, const char *title, uint32_t title_col)
{
	box(p, 0, y, HUD_W, h, COL_CARD);
	box(p, 1, y + 1, HUD_W - 2, TITLE_H - 3, COL_HDR);
	box(p, 0, y, HUD_W, 1, COL_FRAME);
	box(p, 0, y + h - 1, HUD_W, 1, COL_FRAME);
	box(p, 0, y, 1, h, COL_FRAME);
	box(p, HUD_W - 1, y, 1, h, COL_FRAME);
	box(p, 1, y + TITLE_H - 2, HUD_W - 2, 1, COL_FRAME);
	text(v, p, y + 6, title, title_col);
}

typedef struct {
	int top, height, content;
} sec_layout;

static void spread(sec_layout *out, const int *heights, int count)
{
	int total = 0, shown = 0;
	for (int i = 0; i < count; i++)
		if (heights[i]) { total += heights[i]; shown++; }
	if (shown == 0) return;
	total += GAP * (shown - 1);
	const int room = HUD_H - total > 0 ? HUD_H - total : 0;
	int y = 0;
	for (int i = 0, k = 0; i < count; i++)
	{
		out[i] = (sec_layout){ 0, 0, 0 };
		if (!heights[i]) continue;
		const int extra = room * (k + 1) / shown - room * k / shown;
		k++;
		out[i].top = y;
		out[i].height = heights[i] + extra;
		out[i].content = y + TITLE_H + 3 + extra / 2;
		y += out[i].height + GAP;
	}
}

/* Format Gun Ball's 4-byte BCD score (stored as score / 10) with trailing zero. */
static void format_bcd10(char *out, size_t size, uint32_t addr)
{
	char digits[12];
	int n = 0;
	for (int i = 0; i < 4; i++)
	{
		const uint8_t b = read_wram8(addr + (uint32_t)i);
		if ((b >> 4) > 9 || (b & 15) > 9)
		{
			snprintf(out, size, "-");
			return;
		}
		digits[n++] = (char)('0' + (b >> 4));
		digits[n++] = (char)('0' + (b & 15));
	}
	digits[n++] = '0';
	digits[n] = '\0';
	const char *s = digits;
	while (s[0] == '0' && s[1])
		s++;
	snprintf(out, size, "%s", s);
}

/* Compact 8-way joystick + 2 buttons (SHT / BAL) gadget for one player */
static void draw_pad_gadget(const gb_video *v, uint32_t *p, int y, uint8_t port, const char *label, uint32_t accent)
{
	const uint8_t pressed = (uint8_t)~port;
	text(v, p, y, label, accent);
	const int cx = 28, cy = y + 26, s = 8;
	/* Cross: Up(0x01), Down(0x02), Left(0x04), Right(0x08) */
	box(p, cx - s / 2,         cy - s / 2,         s, s, (pressed & 0x0fu) ? accent : COL_UNLIT);
	box(p, cx - s / 2,         cy - s / 2 - s - 1, s, s, (pressed & 0x01u) ? COL_LIT : COL_UNLIT);
	box(p, cx - s / 2,         cy + s / 2 + 1,     s, s, (pressed & 0x02u) ? COL_LIT : COL_UNLIT);
	box(p, cx - s / 2 - s - 1, cy - s / 2,         s, s, (pressed & 0x04u) ? COL_LIT : COL_UNLIT);
	box(p, cx + s / 2 + 1,     cy - s / 2,         s, s, (pressed & 0x08u) ? COL_LIT : COL_UNLIT);

	/* Buttons: Shot (0x10), Ball/Bomb (0x20) */
	const char *const bnames[2] = { "SHT", "BAL" };
	const uint32_t bcols[2] = { COL_RED, COL_CYAN };
	for (int b = 0; b < 2; b++)
	{
		const int bx = 66 + 40 * b;
		box(p, bx, cy - 12, 22, 16, (pressed & (0x10u << b)) ? bcols[b] : COL_UNLIT);
		text_at(v, p, bx - 1, cy + 7, bnames[b], COL_GREY);
	}
}

static void draw_left_panel(const gb_video *v, uint32_t *p, const hud_info *info)
{
	char buf[32];
	const bool playing = hud_is_playing();
	const int players_shown = info->three_players ? 3 : 2;
	const int pad_h = info->three_players ? 46 : 52;

	enum { SEC_SCORE, SEC_PLAYERS, SEC_TIMER, SEC_CONTROLS, SEC_COUNT };
	const int heights[SEC_COUNT] = {
		TITLE_H + 2 * LINE + PAD,
		TITLE_H + (playing ? players_shown * 32 : 42) + PAD,
		info->timer ? TITLE_H + 18 + PAD : 0,
		TITLE_H + players_shown * pad_h + 16 + PAD,
	};
	sec_layout at[SEC_COUNT];
	spread(at, heights, SEC_COUNT);

	/* 1. Top score & credits */
	section(v, p, at[SEC_SCORE].top, at[SEC_SCORE].height, "GUN BALL", COL_YELLOW);
	int y = at[SEC_SCORE].content;
	text(v, p, y, "HI", COL_GREY);
	format_bcd10(buf, sizeof(buf), 0xFF803Au);
	right_text(v, p, y, buf, COL_YELLOW);
	y += LINE;
	text(v, p, y, "CREDITS", COL_GREY);
	const uint8_t credits = read_wram8(0xFEC1C7u);
	snprintf(buf, sizeof(buf), "%02u", (unsigned)(credits > 99 ? 99 : credits));
	right_text(v, p, y, buf, COL_WHITE);

	/* 2. Players */
	section(v, p, at[SEC_PLAYERS].top, at[SEC_PLAYERS].height, playing ? "PLAYERS" : "DEMO MODE", COL_YELLOW);
	y = at[SEC_PLAYERS].content;
	if (!playing)
	{
		text(v, p, y + 6, "INSERT COIN", COL_GREY);
		text(v, p, y + 22, "PRESS START", COL_CYAN);
	}
	else
	{
		static const char *const plabels[3] = { "1P", "2P", "3P" };
		const uint32_t pcols[3] = { COL_CYAN, COL_GREEN, COL_ORANGE };
		for (int i = 0; i < players_shown; i++)
		{
			const uint32_t base = 0xFF2800u + (uint32_t)i * 0x60u;
			const uint8_t lives = read_wram8(base + 0x03u);
			const uint8_t balls = read_wram8(base + 0x27u);
			text(v, p, y, plabels[i], pcols[i]);
			format_bcd10(buf, sizeof(buf), base + 0x10u);
			right_text(v, p, y, buf, COL_WHITE);
			snprintf(buf, sizeof(buf), "LV %02u", (unsigned)(lives > 99 ? 99 : lives));
			text(v, p, y + 11, buf, COL_GREY);
			snprintf(buf, sizeof(buf), "BALL %02u", (unsigned)(balls > 99 ? 99 : balls));
			right_text(v, p, y + 11, buf, COL_GREY);
			if (i + 1 < players_shown)
				box(p, PAD, y + 24, HUD_W - 2 * PAD, 1, COL_UNLIT);
			y += 30;
		}
	}

	/* 3. Speedrun timer */
	if (info->timer)
	{
		section(v, p, at[SEC_TIMER].top, at[SEC_TIMER].height, "TIMER", COL_YELLOW);
		if (info->timer_status == SPEEDRUN_OVER)
			right_text(v, p, at[SEC_TIMER].top + 6, "OVER", COL_RED);
		else if (info->timer_status == SPEEDRUN_RUNNING)
			right_text(v, p, at[SEC_TIMER].top + 6, "RUN", COL_GREEN);
		speedrun_format(buf, sizeof(buf), info->timer_frames);
		const int body_top = at[SEC_TIMER].top + TITLE_H;
		const int body_h = at[SEC_TIMER].height - TITLE_H;
		const int ty = body_top + (body_h - 16) / 2;
		center_text_2x(v, p, ty, buf,
			info->timer_status == SPEEDRUN_RUNNING ? COL_WHITE
			: (info->timer_status == SPEEDRUN_OVER ? COL_GREY : COL_UNLIT));
	}

	/* 4. Live controls */
	section(v, p, at[SEC_CONTROLS].top, at[SEC_CONTROLS].height, "CONTROLS", COL_YELLOW);
	y = at[SEC_CONTROLS].content;
	draw_pad_gadget(v, p, y, (uint8_t)(info->inputs & 0xffu), "P1", COL_CYAN);
	y += pad_h;
	draw_pad_gadget(v, p, y, (uint8_t)((info->inputs >> 8) & 0xffu), "P2", COL_GREEN);
	y += pad_h;
	if (info->three_players)
	{
		draw_pad_gadget(v, p, y, (uint8_t)(info->dsw3 & 0xffu), "P3", COL_ORANGE);
		y += pad_h;
	}
	const bool coin_hit = ((~info->system) & 0x03u) != 0 || (info->three_players && ((~info->dsw3) & 0x80u) != 0);
	const bool start_hit = ((~info->inputs) & 0x8080u) != 0;
	text(v, p, y + 2, "COIN", coin_hit ? COL_YELLOW : COL_UNLIT);
	right_text(v, p, y + 2, "START", start_hit ? COL_YELLOW : COL_UNLIT);
}

static void draw_help_panel(const gb_video *v, uint32_t *p, const hud_info *info)
{
	section(v, p, 0, HUD_H, info->help_title ? info->help_title : "MENU HELP", COL_YELLOW);
	const char *s = info->help_text ? info->help_text : "";
	int y = TITLE_H + 10;
	const int cols = (HUD_W - 2 * PAD) / 8;
	while (*s && y < HUD_H - PAD - 8)
	{
		int n = (int)strlen(s), cut = n;
		if (n > cols)
		{
			cut = cols;
			while (cut > 0 && s[cut] != ' ')
				cut--;
			if (cut == 0)
				cut = cols;
		}
		char line[32];
		snprintf(line, sizeof(line), "%.*s", cut, s);
		text(v, p, y, line, COL_WHITE);
		y += LINE;
		s += cut;
		while (*s == ' ')
			s++;
	}
}

static void draw_right_panel(const gb_video *v, uint32_t *p, const hud_info *info)
{
	if (info->menu)
	{
		draw_help_panel(v, p, info);
		return;
	}

	char buf[32];
	enum { SEC_BOARD, SEC_SLOW, SEC_STATUS, SEC_KEYS, SEC_COUNT };
	const int heights[SEC_COUNT] = {
		TITLE_H + 3 * LINE + PAD,
		TITLE_H + 2 * LINE + 22 + PAD,
		TITLE_H + 2 * LINE + PAD,
		TITLE_H + HUD_HOTKEYS * (LINE - 1) + PAD,
	};
	sec_layout at[SEC_COUNT];
	spread(at, heights, SEC_COUNT);

	/* 1. The Board */
	section(v, p, at[SEC_BOARD].top, at[SEC_BOARD].height, "THE BOARD", COL_YELLOW);
	int y = at[SEC_BOARD].content;
	text(v, p, y, "MODE", COL_GREY);
	right_text(v, p, y, info->board_mode ? "BOARD" : "MAME 1:1", info->board_mode ? COL_GREEN : COL_CYAN);
	y += LINE;
	text(v, p, y, "FPS", COL_GREY);
	snprintf(buf, sizeof(buf), "%.2f", info->fps);
	right_text(v, p, y, buf, COL_WHITE);
	y += LINE;
	text(v, p, y, "CABINET", COL_GREY);
	right_text(v, p, y, info->three_players ? "3P" : "2P", COL_WHITE);

	/* 2. Slowdown */
	section(v, p, at[SEC_SLOW].top, at[SEC_SLOW].height, "SLOWDOWN", COL_YELLOW);
	if (info->recent_lost)
		right_text(v, p, at[SEC_SLOW].top + 6, "NOW", COL_RED);
	y = at[SEC_SLOW].content;
	text(v, p, y, "LOST", COL_GREY);
	snprintf(buf, sizeof(buf), "%u", info->lost_frames);
	right_text(v, p, y, buf, COL_WHITE);
	y += LINE;
	text(v, p, y, "LAST SEC", COL_GREY);
	snprintf(buf, sizeof(buf), "%u", info->recent_lost);
	right_text(v, p, y, buf, info->recent_lost ? COL_RED : COL_WHITE);
	const int gy = y + LINE + 4, gw = HUD_W - 2 * PAD;
	box(p, PAD, gy + 15, gw, 1, COL_FRAME);
	for (int i = 0; i < 60; i++)
	{
		const int x0 = PAD + gw * i / 60;
		const int x1 = PAD + gw * (i + 1) / 60;
		box(p, x0, gy, x1 - x0 > 1 ? x1 - x0 - 1 : 1, 14, info->lost_last[i] ? COL_RED : COL_UNLIT);
	}

	/* 3. Status */
	section(v, p, at[SEC_STATUS].top, at[SEC_STATUS].height, "STATUS", COL_YELLOW);
	y = at[SEC_STATUS].content;
	text(v, p, y, info->paused ? "PAUSED" : (info->replay ? "REPLAY" : "RUNNING"),
		info->paused ? COL_YELLOW : (info->replay ? COL_CYAN : COL_GREEN));
	if (info->recording)
		right_text(v, p, y, "REC", COL_RED);
	text(v, p, y + LINE, "STATE SLOT", COL_GREY);
	snprintf(buf, sizeof(buf), "%d", info->state_slot > 0 ? info->state_slot : 1);
	right_text(v, p, y + LINE, buf, COL_WHITE);

	/* 4. Keys */
	static const char *const klabels[HUD_HOTKEYS] = { "MENU", "PAUSE", "SAVE", "LOAD", "SLOT", "RESET", "REC" };
	section(v, p, at[SEC_KEYS].top, at[SEC_KEYS].height, "KEYS", COL_YELLOW);
	y = at[SEC_KEYS].content;
	for (int i = 0; i < HUD_HOTKEYS; i++)
	{
		text(v, p, y, klabels[i], COL_GREY);
		right_text(v, p, y, info->hot_keys[i][0] ? info->hot_keys[i] : "-", COL_WHITE);
		y += LINE - 1;
	}
}

void hud_draw(const gb_video *video, uint32_t *left, uint32_t *right, const hud_info *info)
{
	for (int i = 0; i < HUD_W * HUD_H; i++)
	{
		left[i] = COL_BG;
		right[i] = COL_BG;
	}
	draw_left_panel(video, left, info);
	draw_right_panel(video, right, info);
}
