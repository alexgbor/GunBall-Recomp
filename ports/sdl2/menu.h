/*
    Name:        menu.h
    Description: in-game pause menu rendered over the upright 240x320 vertical picture in Gun Ball's 8x8 ROM font
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
*/
#ifndef GUNBALL_MENU_H
#define GUNBALL_MENU_H

#include "gunball/video.h"
#include "settings.h"

#include <SDL.h>
#include <stdint.h>

#define MENU_W 240
#define MENU_H 320
#define MENU_REPLAYS 20

enum {
	MENU_STAY,
	MENU_RESUME,
	MENU_RESET,
	MENU_QUIT,
	MENU_SAVE_STATE,
	MENU_LOAD_STATE,
	MENU_PRACTICE,
	MENU_REPLAY,
	MENU_DELETE_REPLAY,
	MENU_KEEP_REPLAY,
	MENU_DROP_REPLAY
};

#define PRACTICE_STAGES     5
#define PRACTICE_MOST_LIVES 9
#define PRACTICE_MOST_BALLS 9

typedef struct practice_setup {
	int stage;   /* 0..PRACTICE_STAGES-1 (Stage 1..5) */
	int lives;   /* 0 = DIP default, 1..9 */
	int balls;   /* 0 = DIP default, 1..9 */
} practice_setup;

enum {
	MENU_CHANGED_NONE       = 0,
	MENU_CHANGED_FULLSCREEN = 1,
	MENU_CHANGED_VOLUME     = 2,
	MENU_CHANGED_ACCURACY   = 4
};

void menu_open(void);
practice_setup menu_practice_setup(void);
void menu_replays(int count, const char labels[][16], const char values[][16]);
int menu_replay_chosen(void);
void menu_show_replays(int entry);
void menu_ask_keep_replay(void);

int menu_event(const SDL_Event *event, settings *s, int *changed);
void menu_draw(const gb_video *video, uint32_t *upright_pixels, const settings *s);
void menu_help(const char **title, const char **text);
void menu_draw_notice(const gb_video *video, uint32_t *upright_pixels, const char *text);

#endif
