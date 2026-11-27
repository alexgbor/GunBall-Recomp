/*
    Name:        hud.h
    Description: side panels (gadgets) drawn in Gun Ball's own 8x8 ROM font beside the vertical 3:4 picture:
                 left: HI-SCORE, CREDITS, P1/P2/P3 live score/lives/balls, speedrun timer, live joystick/button
                 controls; right: board mode & FPS, slowdown monitor with 60-frame bar graph, status, hotkeys,
                 or contextual menu help while the menu is open
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
    After Makaimura Recomp's ports/sdl2/hud.h (BSD-3-Clause).
    Work RAM addresses read-only (verified against Gun Ball's decompiled C and MAME dumps):
      0xFF2800 + 0x60*p (p=0,1,2): player struct (+0x03 lives, +0x10..+0x13 4-byte BCD score/10, +0x27 balls/bombs)
      0xFF803A..0xFF803D:          hi-score (4-byte BCD / 10, default 00 10 00 00 = 1,000,000)
      0xFEC1C7:                    credits
      0xFF9060..0xFF9063:          state handler table pointer (0xE48E while in active gameplay)
*/
#ifndef GUNBALL_HUD_H
#define GUNBALL_HUD_H

#include "gunball/video.h"

#include <stdbool.h>
#include <stdint.h>

/* 20 chars wide x 64 rows high (5:16 aspect, fits cleanly beside a 3:4 vertical screen on 16:9/16:10 displays) */
#define HUD_W 160
#define HUD_H 512
#define HUD_HOTKEYS 7

typedef struct hud_info {
	double fps;
	bool board_mode;
	bool three_players;
	uint32_t lost_frames;
	uint32_t recent_lost;
	uint8_t lost_last[60];
	bool recording;
	bool paused;
	bool replay;
	bool menu;
	const char *help_title;
	const char *help_text;
	uint16_t inputs;       /* INPUTS port (active low: P1 bits 0..7, P2 bits 8..15) */
	uint16_t system;       /* SYSTEM port (active low: coin1 bit 0, coin2 bit 1, service bit 2) */
	uint16_t dsw3;         /* DSW3 port (active low: P3 bits 0..7) */
	char hot_keys[HUD_HOTKEYS][8]; /* MENU, PAUSE, SAVE, LOAD, SLOT, RESET, REC */
	int state_slot;
	bool timer;
	int timer_status;
	uint64_t timer_frames;
} hud_info;

/* Draws left and right HUD_W x HUD_H ARGB8888 panels using Gun Ball's 8x8 ROM font. */
void hud_draw(const gb_video *video, uint32_t *left, uint32_t *right, const hud_info *info);

/* Returns true if Gun Ball is currently in an active gameplay session (not attract/title). */
bool hud_is_playing(void);

#endif
