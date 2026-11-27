/*
    Name:        menu.c
    Description: in-game menu rendered in Gun Ball's 8x8 ROM font (menu.h)
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
    After Makaimura Recomp's ports/sdl2/menu.c (BSD-3-Clause), laid out for Gun Ball's 240x320 vertical screen
    (30 columns x 40 rows of 8x8 characters) with scrolling support on the 3-player controls page.
*/
#include "menu.h"

#include "crt.h"
#include "updater.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#ifndef GUNBALL_VERSION
#define GUNBALL_VERSION "0.1.0"
#endif

enum {
	IT_HEADER, IT_BLANK, IT_RESUME, IT_SAVE_STATE, IT_LOAD_STATE, IT_PRACTICE_PAGE, IT_PRACTICE_STAGE, IT_PRACTICE_LIVES,
	IT_PRACTICE_BALLS, IT_PRACTICE_START, IT_GAME_PAGE, IT_VIDEO_PAGE, IT_CONTROLS_PAGE, IT_REPLAYS_PAGE,
	IT_UPDATE, IT_RESET, IT_QUIT, IT_BACK, IT_DIP, IT_ACCURACY, IT_SPEEDRUN, IT_KEEP_REPLAYS, IT_HIGH_SCORES, IT_CHECK_UPDATES,
	IT_ASPECT, IT_SCALING, IT_SMOOTH, IT_CRT, IT_RECORDING, IT_FULLSCREEN, IT_PANELS, IT_SYNC, IT_VOLUME,
	IT_ACTION, IT_HOTKEY, IT_DEFAULTS, IT_REPLAY, IT_KEEP_REP, IT_DROP_REP
};

typedef struct {
	int kind;
	int arg;
	const char *label;
} menu_item;

static menu_item main_items[20], prac_items[10], game_items[26], video_items[18], ctrl_items[48], rep_items[MENU_REPLAYS + 4], q_items[6];
static char update_label[32];
static int main_count, prac_count, game_count, video_count, ctrl_count, rep_count, q_count;
static practice_setup practice = { 0, 0, 0 };
static char rep_labels[MENU_REPLAYS][16], rep_values[MENU_REPLAYS][16];
static int rep_chosen, confirming = -1;

static menu_item *cur_items = main_items;
static int cur_count, selected, main_selected, scroll_top, capturing;

#define VISIBLE_ROWS 24
#define ROW_H        11
#define TOP_Y        26
#define MARGIN_X     10
#define VALUE_X      126

static const uint32_t C_WHITE  = 0xffF4F6FAu;
static const uint32_t C_YELLOW = 0xffF8D040u;
static const uint32_t C_CYAN   = 0xff50E0F8u;
static const uint32_t C_RED    = 0xffF85868u;
static const uint32_t C_GREY   = 0xff8C9AB8u;
static const uint32_t C_BAR    = 0xff1E3268u;
static const uint32_t C_SHADOW = 0xff04060Eu;

static void add_item(menu_item *list, int *n, int kind, int arg, const char *label)
{
	list[*n].kind = kind;
	list[*n].arg = arg;
	list[*n].label = label;
	(*n)++;
}

static int is_selectable(int i)
{
	return i >= 0 && i < cur_count && cur_items[i].kind != IT_HEADER && cur_items[i].kind != IT_BLANK;
}

static void clamp_scroll(void)
{
	if (cur_count <= VISIBLE_ROWS) { scroll_top = 0; return; }
	if (selected < scroll_top + 2) scroll_top = selected - 2;
	if (selected >= scroll_top + VISIBLE_ROWS - 2) scroll_top = selected - VISIBLE_ROWS + 3;
	if (scroll_top < 0) scroll_top = 0;
	if (scroll_top > cur_count - VISIBLE_ROWS) scroll_top = cur_count - VISIBLE_ROWS;
}

static void show_page(menu_item *page, int count, int sel)
{
	cur_items = page;
	cur_count = count;
	confirming = -1;
	capturing = 0;
	selected = sel;
	if (!is_selectable(selected))
	{
		for (int i = 0; i < cur_count; i++)
			if (is_selectable(i)) { selected = i; break; }
	}
	scroll_top = 0;
	clamp_scroll();
}

static void build_pages(void)
{
	main_count = 0;
	add_item(main_items, &main_count, IT_HEADER, 0, "GUN BALL V" GUNBALL_VERSION);
	add_item(main_items, &main_count, IT_BLANK, 0, "");
	add_item(main_items, &main_count, IT_RESUME, 0, "RESUME");
	add_item(main_items, &main_count, IT_SAVE_STATE, 0, "SAVE STATE");
	add_item(main_items, &main_count, IT_LOAD_STATE, 0, "LOAD STATE");
	add_item(main_items, &main_count, IT_PRACTICE_PAGE, 0, "PRACTICE");
	add_item(main_items, &main_count, IT_GAME_PAGE, 0, "GAME OPTIONS");
	add_item(main_items, &main_count, IT_VIDEO_PAGE, 0, "PICTURE & SOUND");
	add_item(main_items, &main_count, IT_CONTROLS_PAGE, 0, "CONTROLS");
	add_item(main_items, &main_count, IT_REPLAYS_PAGE, 0, "REPLAYS");
	const int ust = updater_state();
	if (ust == UPDATER_AVAILABLE || ust == UPDATER_DOWNLOADING || ust == UPDATER_READY || ust == UPDATER_FAILED)
	{
		snprintf(update_label, sizeof(update_label), "UPDATE V%s", updater_latest());
		add_item(main_items, &main_count, IT_UPDATE, 0, update_label);
	}
	add_item(main_items, &main_count, IT_BLANK, 0, "");
	add_item(main_items, &main_count, IT_RESET, 0, "RESET BOARD");
	add_item(main_items, &main_count, IT_QUIT, 0, "QUIT");

	prac_count = 0;
	add_item(prac_items, &prac_count, IT_HEADER, 0, "PRACTICE");
	add_item(prac_items, &prac_count, IT_BLANK, 0, "");
	add_item(prac_items, &prac_count, IT_PRACTICE_STAGE, 0, "STAGE");
	add_item(prac_items, &prac_count, IT_PRACTICE_LIVES, 0, "LIVES");
	add_item(prac_items, &prac_count, IT_PRACTICE_BALLS, 0, "BALLS");
	add_item(prac_items, &prac_count, IT_BLANK, 0, "");
	add_item(prac_items, &prac_count, IT_PRACTICE_START, 0, "START");
	add_item(prac_items, &prac_count, IT_BACK, 0, "BACK");

	game_count = 0;
	add_item(game_items, &game_count, IT_HEADER, 0, "GAME OPTIONS");
	add_item(game_items, &game_count, IT_ACCURACY, 0, "ACCURACY");
	add_item(game_items, &game_count, IT_SPEEDRUN, 0, "SPEEDRUN TIMER");
	add_item(game_items, &game_count, IT_KEEP_REPLAYS, 0, "KEEP REPLAYS");
	add_item(game_items, &game_count, IT_HIGH_SCORES, 0, "HIGH SCORES");
	add_item(game_items, &game_count, IT_CHECK_UPDATES, 0, "AUTO UPDATES");
	add_item(game_items, &game_count, IT_HEADER, 0, "DIP SWITCHES");
	static const char *const dip_labels[10] = {
		"LIVES", "DIFFICULTY", "PLAYERS", "COIN A", "COIN B",
		"2 CREDITS", "SPLIT CHUTES", "SHOT START", "DEMO SOUNDS", "FLIP SCREEN"
	};
	for (int i = 0; i < settings_dip_count(); i++)
		add_item(game_items, &game_count, IT_DIP, i, dip_labels[i]);
	add_item(game_items, &game_count, IT_BLANK, 0, "");
	add_item(game_items, &game_count, IT_BACK, 0, "BACK");

	video_count = 0;
	add_item(video_items, &video_count, IT_HEADER, 0, "PICTURE & SOUND");
	add_item(video_items, &video_count, IT_ASPECT, 0, "SHAPE");
	add_item(video_items, &video_count, IT_SCALING, 0, "SCALING");
	add_item(video_items, &video_count, IT_SMOOTH, 0, "PIXELS");
	add_item(video_items, &video_count, IT_CRT, 0, "CRT");
	add_item(video_items, &video_count, IT_RECORDING, 0, "RECORDING");
	add_item(video_items, &video_count, IT_FULLSCREEN, 0, "FULL SCREEN");
	add_item(video_items, &video_count, IT_PANELS, 0, "SIDE PANELS");
	add_item(video_items, &video_count, IT_SYNC, 0, "SYNC");
	add_item(video_items, &video_count, IT_VOLUME, 0, "VOLUME");
	add_item(video_items, &video_count, IT_BLANK, 0, "");
	add_item(video_items, &video_count, IT_BACK, 0, "BACK");

	static const char *const act_labels[ACTIONS] = {
		"UP", "DOWN", "LEFT", "RIGHT", "SHOT", "BALL", "START 1P", "COIN 1",
		"UP", "DOWN", "LEFT", "RIGHT", "SHOT", "BALL", "START 2P", "COIN 2",
		"UP", "DOWN", "LEFT", "RIGHT", "SHOT", "BALL", "COIN 3",
		"SERVICE"
	};
	static const char *const hk_labels[HOTKEYS] = {
		"MENU", "PAUSE", "SAVE STATE", "LOAD STATE", "STATE SLOT", "RESET", "FULL SCREEN", "RECORD", "QUIT"
	};
	ctrl_count = 0;
	add_item(ctrl_items, &ctrl_count, IT_HEADER, 0, "PLAYER 1");
	for (int a = ACTION_P1_FIRST; a < ACTION_P2_FIRST; a++)
		add_item(ctrl_items, &ctrl_count, IT_ACTION, a, act_labels[a]);
	add_item(ctrl_items, &ctrl_count, IT_HEADER, 0, "PLAYER 2");
	for (int a = ACTION_P2_FIRST; a < ACTION_P3_FIRST; a++)
		add_item(ctrl_items, &ctrl_count, IT_ACTION, a, act_labels[a]);
	add_item(ctrl_items, &ctrl_count, IT_HEADER, 0, "PLAYER 3");
	for (int a = ACTION_P3_FIRST; a < ACTION_SERVICE; a++)
		add_item(ctrl_items, &ctrl_count, IT_ACTION, a, act_labels[a]);
	add_item(ctrl_items, &ctrl_count, IT_ACTION, ACTION_SERVICE, act_labels[ACTION_SERVICE]);
	add_item(ctrl_items, &ctrl_count, IT_HEADER, 0, "WINDOW KEYS");
	for (int h = 0; h < HOTKEYS; h++)
		add_item(ctrl_items, &ctrl_count, IT_HOTKEY, h, hk_labels[h]);
	add_item(ctrl_items, &ctrl_count, IT_BLANK, 0, "");
	add_item(ctrl_items, &ctrl_count, IT_DEFAULTS, 0, "ALL TO DEFAULTS");
	add_item(ctrl_items, &ctrl_count, IT_BACK, 0, "BACK");
}

void menu_open(void)
{
	build_pages();
	show_page(main_items, main_count, main_selected);
}

practice_setup menu_practice_setup(void)
{
	return practice;
}

void menu_replays(int count, const char labels[][16], const char values[][16])
{
	if (count > MENU_REPLAYS) count = MENU_REPLAYS;
	rep_count = 0;
	add_item(rep_items, &rep_count, IT_HEADER, 0, count ? "REPLAYS" : "NO REPLAYS YET");
	for (int i = 0; i < count; i++)
	{
		memcpy(rep_labels[i], labels[i], 16);
		memcpy(rep_values[i], values[i], 16);
		add_item(rep_items, &rep_count, IT_REPLAY, i, rep_labels[i]);
	}
	add_item(rep_items, &rep_count, IT_BLANK, 0, "");
	add_item(rep_items, &rep_count, IT_BACK, 0, "BACK");
}

int menu_replay_chosen(void) { return rep_chosen; }

void menu_show_replays(int entry)
{
	show_page(rep_items, rep_count, 0);
	for (int i = 0; i < cur_count; i++)
		if (cur_items[i].kind == IT_REPLAY && cur_items[i].arg <= entry)
			selected = i;
	clamp_scroll();
}

void menu_ask_keep_replay(void)
{
	if (!main_count) build_pages();
	q_count = 0;
	add_item(q_items, &q_count, IT_HEADER, 0, "GAME OVER");
	add_item(q_items, &q_count, IT_BLANK, 0, "");
	add_item(q_items, &q_count, IT_KEEP_REP, 0, "KEEP REPLAY");
	add_item(q_items, &q_count, IT_DROP_REP, 0, "DISCARD");
	show_page(q_items, q_count, 0);
}

static void move_sel(int dir)
{
	for (int step = 0; step < cur_count; step++)
	{
		selected = (selected + dir + cur_count) % cur_count;
		if (is_selectable(selected)) break;
	}
	confirming = -1;
	clamp_scroll();
}

static void adjust_item(settings *s, int dir, int *changed)
{
	const menu_item it = cur_items[selected];
	switch (it.kind)
	{
	case IT_SAVE_STATE:
	case IT_LOAD_STATE:
		s->state_slot = ((s->state_slot - 1 + dir + STATE_SLOTS) % STATE_SLOTS) + 1;
		break;
	case IT_PRACTICE_STAGE:
		practice.stage = (practice.stage + dir + PRACTICE_STAGES) % PRACTICE_STAGES;
		break;
	case IT_PRACTICE_LIVES:
		practice.lives = (practice.lives + dir + PRACTICE_MOST_LIVES + 1) % (PRACTICE_MOST_LIVES + 1);
		break;
	case IT_PRACTICE_BALLS:
		practice.balls = (practice.balls + dir + PRACTICE_MOST_BALLS + 1) % (PRACTICE_MOST_BALLS + 1);
		break;
	case IT_DIP:          settings_dip_step(s, it.arg, dir); break;
	case IT_ACCURACY:     s->accuracy = !s->accuracy; *changed |= MENU_CHANGED_ACCURACY; break;
	case IT_SPEEDRUN:     s->speedrun_timer = !s->speedrun_timer; break;
	case IT_KEEP_REPLAYS:  s->keep_replays = !s->keep_replays; break;
	case IT_HIGH_SCORES:   s->keep_high_scores = !s->keep_high_scores; break;
	case IT_CHECK_UPDATES: s->check_updates = !s->check_updates; break;
	case IT_ASPECT:        s->aspect = (s->aspect + dir + ASPECTS) % ASPECTS; break;
	case IT_SCALING:       s->scaling = (s->scaling + dir + SCALINGS) % SCALINGS; break;
	case IT_SMOOTH:        s->smooth = !s->smooth; break;
	case IT_CRT:           s->crt = (s->crt + dir + CRT_STYLES) % CRT_STYLES; break;
	case IT_RECORDING:     s->recording = (s->recording + dir + RECORDINGS) % RECORDINGS; break;
	case IT_FULLSCREEN:   s->fullscreen = !s->fullscreen; *changed |= MENU_CHANGED_FULLSCREEN; break;
	case IT_PANELS:       s->panels = !s->panels; break;
	case IT_SYNC:         s->sync = (s->sync + dir + SYNCS) % SYNCS; break;
	case IT_VOLUME:
		s->volume += dir * 5;
		if (s->volume < 0) s->volume = 0;
		if (s->volume > 100) s->volume = 100;
		*changed |= MENU_CHANGED_VOLUME;
		break;
	default: break;
	}
}

int menu_event(const SDL_Event *ev, settings *s, int *changed)
{
	*changed = MENU_CHANGED_NONE;
	if (capturing)
	{
		const menu_item it = cur_items[selected];
		if (ev->type == SDL_KEYDOWN && !ev->key.repeat)
		{
			if (ev->key.keysym.scancode != SDL_SCANCODE_ESCAPE)
			{
				if (it.kind == IT_ACTION)
				{
					for (int i = 0; i < BINDINGS_MAX; i++) s->keys[it.arg][i] = SDL_SCANCODE_UNKNOWN;
					s->keys[it.arg][0] = ev->key.keysym.scancode;
				}
				else if (it.kind == IT_HOTKEY)
				{
					for (int i = 0; i < BINDINGS_MAX; i++) s->hot_keys[it.arg][i] = SDL_SCANCODE_UNKNOWN;
					s->hot_keys[it.arg][0] = ev->key.keysym.scancode;
				}
			}
			capturing = 0;
		}
		else if (ev->type == SDL_CONTROLLERBUTTONDOWN && it.kind == IT_ACTION)
		{
			for (int i = 0; i < BINDINGS_MAX; i++) s->buttons[it.arg][i].kind = PAD_NONE;
			s->buttons[it.arg][0].kind = PAD_BUTTON;
			s->buttons[it.arg][0].index = ev->cbutton.button;
			capturing = 0;
		}
		return MENU_STAY;
	}

	int nav = 0; /* 1=up, 2=down, 3=left, 4=right, 5=enter, 6=back, 7=del */
	if (ev->type == SDL_KEYDOWN)
	{
		switch (ev->key.keysym.scancode)
		{
		case SDL_SCANCODE_UP:     nav = 1; break;
		case SDL_SCANCODE_DOWN:   nav = 2; break;
		case SDL_SCANCODE_LEFT:   nav = 3; break;
		case SDL_SCANCODE_RIGHT:  nav = 4; break;
		case SDL_SCANCODE_RETURN:
		case SDL_SCANCODE_KP_ENTER:
		case SDL_SCANCODE_SPACE:  nav = 5; break;
		case SDL_SCANCODE_ESCAPE:
		case SDL_SCANCODE_BACKSPACE: nav = 6; break;
		case SDL_SCANCODE_DELETE: nav = 7; break;
		default: break;
		}
	}
	else if (ev->type == SDL_CONTROLLERBUTTONDOWN)
	{
		switch (ev->cbutton.button)
		{
		case SDL_CONTROLLER_BUTTON_DPAD_UP:    nav = 1; break;
		case SDL_CONTROLLER_BUTTON_DPAD_DOWN:  nav = 2; break;
		case SDL_CONTROLLER_BUTTON_DPAD_LEFT:  nav = 3; break;
		case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: nav = 4; break;
		case SDL_CONTROLLER_BUTTON_A:          nav = 5; break;
		case SDL_CONTROLLER_BUTTON_B:          nav = 6; break;
		case SDL_CONTROLLER_BUTTON_X:          nav = 7; break;
		default: break;
		}
	}
	if (!nav) return MENU_STAY;

	if (nav == 1) { move_sel(-1); return MENU_STAY; }
	if (nav == 2) { move_sel(1); return MENU_STAY; }
	if (nav == 3) { adjust_item(s, -1, changed); return MENU_STAY; }
	if (nav == 4) { adjust_item(s, 1, changed); return MENU_STAY; }

	if (nav == 6)
	{
		if (cur_items == q_items) return MENU_DROP_REPLAY;
		if (cur_items != main_items) { show_page(main_items, main_count, main_selected); return MENU_STAY; }
		return MENU_RESUME;
	}

	const menu_item it = cur_items[selected];
	if (nav == 7)
	{
		if (it.kind == IT_ACTION || it.kind == IT_HOTKEY)
		{
			settings def;
			settings_defaults(&def);
			if (it.kind == IT_ACTION)
			{
				memcpy(s->keys[it.arg], def.keys[it.arg], sizeof(def.keys[0]));
				memcpy(s->buttons[it.arg], def.buttons[it.arg], sizeof(def.buttons[0]));
			}
			else
				memcpy(s->hot_keys[it.arg], def.hot_keys[it.arg], sizeof(def.hot_keys[0]));
		}
		else if (it.kind == IT_REPLAY)
		{
			confirming = it.arg;
		}
		return MENU_STAY;
	}

	/* Enter / Confirm */
	switch (it.kind)
	{
	case IT_RESUME:        return MENU_RESUME;
	case IT_SAVE_STATE:    return MENU_SAVE_STATE;
	case IT_LOAD_STATE:    return MENU_LOAD_STATE;
	case IT_PRACTICE_START: return MENU_PRACTICE;
	case IT_RESET:         return MENU_RESET;
	case IT_QUIT:          return MENU_QUIT;
	case IT_KEEP_REP:      return MENU_KEEP_REPLAY;
	case IT_DROP_REP:      return MENU_DROP_REPLAY;
	case IT_PRACTICE_PAGE: main_selected = selected; show_page(prac_items, prac_count, 0); break;
	case IT_GAME_PAGE:     main_selected = selected; show_page(game_items, game_count, 0); break;
	case IT_VIDEO_PAGE:    main_selected = selected; show_page(video_items, video_count, 0); break;
	case IT_CONTROLS_PAGE: main_selected = selected; show_page(ctrl_items, ctrl_count, 0); break;
	case IT_REPLAYS_PAGE:  main_selected = selected; show_page(rep_items, rep_count, 0); break;
	case IT_UPDATE:
		if (updater_state() == UPDATER_AVAILABLE || updater_state() == UPDATER_FAILED)
			updater_download();
		break;
	case IT_BACK:          show_page(main_items, main_count, main_selected); break;
	case IT_ACTION:
	case IT_HOTKEY:        capturing = 1; break;
	case IT_DEFAULTS:
	{
		settings def;
		settings_defaults(&def);
		memcpy(s->keys, def.keys, sizeof(s->keys));
		memcpy(s->hot_keys, def.hot_keys, sizeof(s->hot_keys));
		memcpy(s->buttons, def.buttons, sizeof(s->buttons));
		break;
	}
	case IT_REPLAY:
		rep_chosen = it.arg;
		if (confirming == it.arg) { confirming = -1; return MENU_DELETE_REPLAY; }
		return MENU_REPLAY;
	default:
		adjust_item(s, 1, changed);
		break;
	}
	return MENU_STAY;
}

/* --- Rendering over 240x320 upright framebuffer -------------------------------------------------------------- */

static void draw_char(const gb_video *v, uint32_t *pix, int x0, int y0, char c, uint32_t col)
{
	const unsigned char uc = (unsigned char)toupper((unsigned char)c);
	if (uc <= ' ' || uc > 0x7fu) return;
	for (int y = 0; y < 8; y++)
	{
		const int py = y0 + y;
		if ((unsigned)py >= MENU_H) continue;
		for (int x = 0; x < 8; x++)
		{
			const int px = x0 + x;
			if ((unsigned)px >= MENU_W) continue;
			const int pen = gb_video_char_pen(v, uc, x, y);
			if (pen == 0) continue;
			pix[py * MENU_W + px] = (pen == 15) ? col : C_SHADOW;
		}
	}
}

static void draw_str(const gb_video *v, uint32_t *pix, int x, int y, const char *s, uint32_t col, int max_chars)
{
	for (int i = 0; s[i] && i < max_chars && x < MENU_W; i++, x += 8)
		draw_char(v, pix, x, y, s[i], col);
}

static void item_value(const menu_item it, const settings *s, char *out, size_t sz)
{
	out[0] = '\0';
	switch (it.kind)
	{
	case IT_SAVE_STATE:
	case IT_LOAD_STATE:   snprintf(out, sz, "SLOT %d", s->state_slot); break;
	case IT_PRACTICE_STAGE:
	{
		static const char *const snames[PRACTICE_STAGES] = {
			"1 COMBAT", "2 FOOTBALL", "3 GHOST", "4 ALIENS", "5 SPACE"
		};
		snprintf(out, sz, "%s", snames[practice.stage % PRACTICE_STAGES]);
		break;
	}
	case IT_PRACTICE_LIVES:
		if (!practice.lives) snprintf(out, sz, "DIP");
		else snprintf(out, sz, "%d", practice.lives);
		break;
	case IT_PRACTICE_BALLS:
		if (!practice.balls) snprintf(out, sz, "DIP");
		else snprintf(out, sz, "%d", practice.balls);
		break;
	case IT_DIP:
	{
		const char *v = settings_dip_value(s, it.arg);
		int c = 0, cr = 0;
		if (strstr(v, "coin") && sscanf(v, "%d %*s %d %*s", &c, &cr) == 2)
			snprintf(out, sz, "%dC/%dCR", c, cr);
		else
			snprintf(out, sz, "%s", v);
		break;
	}
	case IT_ACCURACY:     snprintf(out, sz, "%s", s->accuracy ? "BOARD" : "MAME 1:1"); break;
	case IT_SPEEDRUN:     snprintf(out, sz, "%s", s->speedrun_timer ? "ON" : "OFF"); break;
	case IT_KEEP_REPLAYS:  snprintf(out, sz, "%s", s->keep_replays ? "ON" : "OFF"); break;
	case IT_HIGH_SCORES:   snprintf(out, sz, "%s", s->keep_high_scores ? "ON" : "OFF"); break;
	case IT_CHECK_UPDATES: snprintf(out, sz, "%s", s->check_updates ? "ON" : "OFF"); break;
	case IT_UPDATE:
		if (updater_state() == UPDATER_DOWNLOADING) snprintf(out, sz, "%d%%", updater_progress());
		else if (updater_state() == UPDATER_READY)  snprintf(out, sz, "INSTALLING");
		else if (updater_state() == UPDATER_FAILED) snprintf(out, sz, "RETRY");
		else snprintf(out, sz, "DOWNLOAD");
		break;
	case IT_ASPECT:        snprintf(out, sz, "%s", settings_aspect_names[s->aspect]); break;
	case IT_SCALING:       snprintf(out, sz, "%s", settings_scaling_names[s->scaling]); break;
	case IT_SMOOTH:        snprintf(out, sz, "%s", s->smooth ? "SMOOTH" : "SHARP"); break;
	case IT_CRT:           snprintf(out, sz, "%s", settings_crt_names[s->crt]); break;
	case IT_RECORDING:     snprintf(out, sz, "%s", settings_recording_names[s->recording]); break;
	case IT_FULLSCREEN:   snprintf(out, sz, "%s", s->fullscreen ? "ON" : "OFF"); break;
	case IT_PANELS:       snprintf(out, sz, "%s", s->panels ? "ON" : "OFF"); break;
	case IT_SYNC:         snprintf(out, sz, "%s", s->sync == SYNC_DISPLAY ? "DISPLAY" : "BOARD 58HZ"); break;
	case IT_VOLUME:       snprintf(out, sz, "%d%%", s->volume); break;
	case IT_ACTION:
	{
		const SDL_Scancode sc = s->keys[it.arg][0];
		const char *kn = sc != SDL_SCANCODE_UNKNOWN ? SDL_GetScancodeName(sc) : "-";
		snprintf(out, sz, "%s", kn && *kn ? kn : "-");
		break;
	}
	case IT_HOTKEY:
	{
		const SDL_Scancode sc = s->hot_keys[it.arg][0];
		const char *kn = sc != SDL_SCANCODE_UNKNOWN ? SDL_GetScancodeName(sc) : "-";
		snprintf(out, sz, "%s", kn && *kn ? kn : "-");
		break;
	}
	case IT_REPLAY:
		snprintf(out, sz, "%s", confirming == it.arg ? "DEL? ENTER" : rep_values[it.arg]);
		break;
	default: break;
	}
}

void menu_draw(const gb_video *video, uint32_t *pix, const settings *s)
{
	/* Darken the paused game picture behind the menu */
	for (int i = 0; i < MENU_W * MENU_H; i++)
	{
		const uint32_t c = pix[i];
		const uint32_t r = ((c >> 16) & 0xffu) * 3u >> 4;
		const uint32_t g = ((c >> 8) & 0xffu) * 3u >> 4;
		const uint32_t b = (c & 0xffu) * 3u >> 4;
		pix[i] = 0xff000000u | (r << 16) | (g << 8) | b;
	}

	const int end = scroll_top + VISIBLE_ROWS < cur_count ? scroll_top + VISIBLE_ROWS : cur_count;
	for (int idx = scroll_top; idx < end; idx++)
	{
		const int row = idx - scroll_top;
		const int y = TOP_Y + row * ROW_H;
		const menu_item it = cur_items[idx];
		if (idx == selected)
		{
			for (int dy = -1; dy < 9; dy++)
				for (int x = 4; x < MENU_W - 4; x++)
					if ((unsigned)(y + dy) < MENU_H)
						pix[(y + dy) * MENU_W + x] = C_BAR;
		}
		if (it.kind == IT_HEADER)
		{
			draw_str(video, pix, MARGIN_X, y, it.label, C_YELLOW, 28);
			continue;
		}
		if (it.kind == IT_BLANK) continue;

		char val[32];
		if (idx == selected && capturing)
			snprintf(val, sizeof(val), "PRESS KEY...");
		else
			item_value(it, s, val, sizeof(val));

		const uint32_t lcol = (idx == selected) ? C_YELLOW : C_WHITE;
		draw_str(video, pix, MARGIN_X, y, it.label, lcol, val[0] ? 14 : 26);
		if (val[0])
		{
			const uint32_t vcol = (idx == selected && capturing) ? C_RED : C_CYAN;
			draw_str(video, pix, VALUE_X, y, val, vcol, 13);
		}
	}

	/* Scroll indicators + bottom hint bar */
	if (scroll_top > 0)
		draw_str(video, pix, MENU_W - 18, TOP_Y - 10, "+", C_GREY, 1);
	if (end < cur_count)
		draw_str(video, pix, MENU_W - 18, TOP_Y + VISIBLE_ROWS * ROW_H + 2, "+", C_GREY, 1);

	const char *hint = capturing ? "ESC TO CANCEL"
		: (cur_items == ctrl_items ? "ENTER:BIND DEL:DEF" : "ARROWS  ENTER  ESC");
	draw_str(video, pix, MARGIN_X, MENU_H - 14, hint, C_GREY, 28);
}

void menu_draw_notice(const gb_video *video, uint32_t *pix, const char *text)
{
	if (!text || !text[0]) return;
	const int len = (int)strlen(text);
	const int w = len * 8 + 12;
	const int x0 = (MENU_W - w) / 2;
	const int y0 = MENU_H - 22;
	for (int y = y0 - 3; y < y0 + 11; y++)
		for (int x = x0; x < x0 + w; x++)
			if ((unsigned)x < MENU_W && (unsigned)y < MENU_H)
				pix[y * MENU_W + x] = 0xff0A1228u;
	draw_str(video, pix, x0 + 6, y0, text, C_YELLOW, 28);
}

void menu_help(const char **title, const char **text)
{
	const menu_item it = cur_items[selected];
	*title = it.label && it.label[0] ? it.label : "MENU";
	switch (it.kind)
	{
	case IT_RESUME:        *text = "RETURN TO THE GAME."; break;
	case IT_SAVE_STATE:    *text = "SAVE BOARD AND SOUND STATE TO THE CHOSEN SLOT (LEFT/RIGHT TO PICK SLOT 1-8)."; break;
	case IT_LOAD_STATE:    *text = "LOAD THE SAVED STATE FROM THE CHOSEN SLOT (LEFT/RIGHT TO PICK SLOT 1-8)."; break;
	case IT_PRACTICE_PAGE: *text = "START A PRACTICE RUN AT ANY OF THE 5 STAGES WITH CUSTOM LIVES AND BALLS."; break;
	case IT_PRACTICE_STAGE:*text = "CHOOSE THE STARTING STAGE: COMBAT FIELD, FOOTBALL, GHOST TOWN, ALIENS OR SPACE."; break;
	case IT_PRACTICE_LIVES:*text = "PLAYER 1 LIVES FOR PRACTICE, OR DIP TO USE THE BOARD DIP SWITCH SETTING."; break;
	case IT_PRACTICE_BALLS:*text = "PLAYER 1 BOMBS/BALLS FOR PRACTICE, OR DIP FOR THE DEFAULT (2)."; break;
	case IT_PRACTICE_START:*text = "LAUNCH IMMEDIATELY INTO THE CHOSEN STAGE ON THE LIVE BOARD."; break;
	case IT_GAME_PAGE:     *text = "ACCURACY MODE, DIP SWITCHES, SPEEDRUN TIMER, REPLAYS AND HIGH SCORES."; break;
	case IT_VIDEO_PAGE:    *text = "ASPECT RATIO, SCALING, CRT LOOK, SIDE PANELS, SYNC AND AUDIO VOLUME."; break;
	case IT_CONTROLS_PAGE: *text = "BIND KEYBOARD AND GAMEPAD CONTROLS FOR PLAYERS 1, 2 AND 3."; break;
	case IT_REPLAYS_PAGE:  *text = "WATCH OR DELETE SAVED REPLAYS. REPLAYS PLAY FRAME FOR FRAME."; break;
	case IT_RESET:         *text = "POWER-CYCLE THE BOARD AND APPLY CHANGED DIP SWITCHES."; break;
	case IT_QUIT:          *text = "SAVE SETTINGS AND EXIT GUN BALL RECOMP."; break;
	case IT_DIP:           *text = settings_dip_help(it.arg); break;
	case IT_ACCURACY:      *text = "MAME 1:1 MATCHES MAME 0.289 EXACTLY. BOARD MODE USES THE REAL JN-00.17L PRIORITY PROM."; break;
	case IT_SPEEDRUN:      *text = "SHOW THE BOARD-FRAME SPEEDRUN TIMER IN THE LEFT SIDE PANEL."; break;
	case IT_KEEP_REPLAYS:  *text = "ASK AT GAME OVER WHETHER TO KEEP THE RUN AS A REPLAY."; break;
	case IT_HIGH_SCORES:   *text = "PERSIST TOP SCORES IN GUNBALL.HI BETWEEN SESSIONS."; break;
	case IT_CHECK_UPDATES: *text = "CHECK GITHUB RELEASES ON STARTUP FOR NEWER VERSIONS."; break;
	case IT_UPDATE:        *text = "DOWNLOAD AND INSTALL THE NEWEST GITHUB RELEASE, KEEPING SETTINGS AND ROMS."; break;
	case IT_RECORDING:     *text = "F12 FORMAT: 1080P OR 1440P MP4 (WITH PANELS/CRT), OR LOSSLESS BOARD AVI."; break;
	case IT_ASPECT:        *text = "3:4 FOR VERTICAL ARCADE MONITOR SHAPE, OR SQUARE 240X320 PIXELS."; break;
	case IT_SCALING:       *text = "FIT TO WINDOW, INTEGER MULTIPLES ONLY, OR STRETCH TO FILL."; break;
	case IT_SMOOTH:        *text = "SHARP INTEGER PRESCALE OR SMOOTH BILINEAR FILTERING."; break;
	case IT_CRT:           *text = "LINEAR-LIGHT VERTICAL TATE CRT SIMULATION: SCANLINES, ARCADE OR PVM."; break;
	case IT_FULLSCREEN:    *text = "TOGGLE DESKTOP FULL SCREEN (F11)."; break;
	case IT_PANELS:        *text = "SHOW LIVE GAME GADGETS BESIDE THE VERTICAL SCREEN IN WIDE WINDOWS."; break;
	case IT_SYNC:          *text = "BOARD 58HZ FOR EXACT ARCADE PACE, OR DISPLAY FOR SMOOTH VSYNC."; break;
	case IT_VOLUME:        *text = "MASTER AUDIO VOLUME (0 TO 100 PERCENT)."; break;
	case IT_ACTION:        *text = "PRESS ENTER THEN A KEY OR GAMEPAD BUTTON. DELETE RESTORES DEFAULT."; break;
	case IT_HOTKEY:        *text = "PRESS ENTER THEN A KEY TO BIND THIS WINDOW HOTKEY. DELETE FOR DEFAULT."; break;
	case IT_DEFAULTS:      *text = "RESTORE ALL KEYBOARD AND GAMEPAD BINDINGS TO DEFAULTS."; break;
	case IT_REPLAY:        *text = "ENTER TO WATCH THIS REPLAY. PRESS DELETE THEN ENTER TO REMOVE IT."; break;
	case IT_KEEP_REP:      *text = "SAVE THIS GAME TO THE REPLAYS FOLDER."; break;
	case IT_DROP_REP:      *text = "DISCARD THIS GAME'S RECORDING."; break;
	default:               *text = "USE ARROW KEYS AND ENTER TO CHOOSE, ESC TO GO BACK."; break;
	}
}
