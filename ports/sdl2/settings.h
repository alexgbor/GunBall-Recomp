/*
    Name:        settings.h
    Description: gunball.ini settings: DIP switches (from mame gunball -listxml), video/CRT/panels, audio,
                 and 3-player keyboard + gamepad bindings
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
    After Makaimura Recomp's ports/sdl2/settings.h (BSD-3-Clause), adapted to Gun Ball's 3-player vertical board.
*/
#ifndef GUNBALL_SETTINGS_H
#define GUNBALL_SETTINGS_H

#include <SDL.h>
#include <stdbool.h>
#include <stdint.h>

enum {
	/* Player 1 (INPUTS bits 0..7, SYSTEM bits 0,2) */
	ACTION_P1_UP, ACTION_P1_DOWN, ACTION_P1_LEFT, ACTION_P1_RIGHT,
	ACTION_P1_SHOT, ACTION_P1_BALL, ACTION_P1_START, ACTION_COIN1,
	/* Player 2 (INPUTS bits 8..15, SYSTEM bit 1) */
	ACTION_P2_UP, ACTION_P2_DOWN, ACTION_P2_LEFT, ACTION_P2_RIGHT,
	ACTION_P2_SHOT, ACTION_P2_BALL, ACTION_P2_START, ACTION_COIN2,
	/* Player 3 (DSW3 at 0x320000, bits 0..7) */
	ACTION_P3_UP, ACTION_P3_DOWN, ACTION_P3_LEFT, ACTION_P3_RIGHT,
	ACTION_P3_SHOT, ACTION_P3_BALL, ACTION_COIN3,
	/* Service */
	ACTION_SERVICE,
	ACTIONS
};

#define ACTION_P1_FIRST ACTION_P1_UP
#define ACTION_P2_FIRST ACTION_P2_UP
#define ACTION_P3_FIRST ACTION_P3_UP

enum {
	HOTKEY_MENU,
	HOTKEY_PAUSE,
	HOTKEY_SAVE_STATE,
	HOTKEY_LOAD_STATE,
	HOTKEY_STATE_SLOT,
	HOTKEY_RESET,
	HOTKEY_FULLSCREEN,
	HOTKEY_RECORD,
	HOTKEY_QUIT,
	HOTKEYS
};

#define STATE_SLOTS 8

#define BINDINGS_MAX 4

enum { ASPECT_MONITOR, ASPECT_PIXELS, ASPECTS };                 /* 3:4 vertical monitor; square 240x320 pixels */
enum { SCALING_FIT, SCALING_INTEGER, SCALING_STRETCH, SCALINGS };
enum { RECORD_1080, RECORD_1440, RECORD_BOARD, RECORDINGS };
enum { SYNC_BOARD, SYNC_DISPLAY, SYNCS };
enum { PAD_NONE, PAD_BUTTON, PAD_TRIGGER };

typedef struct pad_input {
	int kind;
	int index;
} pad_input;

typedef struct settings {
	/* [game]: 16-bit DIP bank as read through DECO 146 (default 0x7FFF) */
	uint16_t dsw;
	int accuracy;           /* 0 = MAME 1:1, 1 = Board mode */
	bool keep_high_scores;
	bool keep_replays;
	bool check_updates;
	bool speedrun_timer;
	/* [window] */
	int scale;              /* default window height in 320-pixel multiples (e.g. 3 -> 960p) */
	bool fullscreen;
	/* [video] */
	int aspect;
	int scaling;
	bool smooth;
	int crt;                /* crt.h CRT_* */
	int recording;          /* RECORD_1080, RECORD_1440, RECORD_BOARD */
	bool vsync;
	bool panels;            /* side HUD gadgets in wide windows */
	int sync;               /* SYNC_BOARD (58 Hz exact) or SYNC_DISPLAY */
	/* [sound] */
	bool sound;
	int volume;             /* 0..100 */
	int latency;            /* ms */
	/* [files] */
	char rom[512];
	/* [keyboard], [gamepad] */
	SDL_Scancode keys[ACTIONS][BINDINGS_MAX];
	SDL_Scancode hot_keys[HOTKEYS][BINDINGS_MAX];
	pad_input buttons[ACTIONS][BINDINGS_MAX];
	pad_input menu_buttons[BINDINGS_MAX];
	bool left_stick;
	int stick_dead;         /* % */
	/* Runtime-only (not written to ini) */
	int state_slot;         /* 1..STATE_SLOTS */
} settings;

extern const char *const settings_action_names[ACTIONS];
extern const char *const settings_hotkey_names[HOTKEYS];
extern const char *const settings_aspect_names[ASPECTS];
extern const char *const settings_scaling_names[SCALINGS];
extern const char *const settings_crt_names[4];
extern const char *const settings_recording_names[RECORDINGS];

int settings_dip_count(void);
const char *settings_dip_name(int dip);
const char *settings_dip_value(const settings *s, int dip);
const char *settings_dip_help(int dip);
void settings_dip_step(settings *s, int dip, int direction);

void settings_defaults(settings *s);
const char *settings_load(settings *s, const char *path, bool *written);
const char *settings_save(const settings *s, const char *path);

bool settings_pad_pressed(SDL_GameController *pad, pad_input input);
const char *settings_pad_name(pad_input input);

#endif
