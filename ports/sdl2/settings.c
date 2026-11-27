/*
    Name:        settings.c
    Description: gunball.ini loader/saver and Gun Ball's 10 DIP switches (settings.h)
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
    DIP switch definitions after MAME 0.289's rohga.cpp (INPUT_PORTS_START(nitrobal), mame gunball -listxml).
*/
#include "settings.h"

#include "gunball/board.h"
#include "gunball/video.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *const settings_action_names[ACTIONS] = {
	"p1_up", "p1_down", "p1_left", "p1_right", "p1_shot", "p1_ball", "start1", "coin1",
	"p2_up", "p2_down", "p2_left", "p2_right", "p2_shot", "p2_ball", "start2", "coin2",
	"p3_up", "p3_down", "p3_left", "p3_right", "p3_shot", "p3_ball", "coin3",
	"service"
};

const char *const settings_hotkey_names[HOTKEYS] = {
	"menu", "pause", "save_state", "load_state", "state_slot", "reset", "fullscreen", "record", "quit"
};

const char *const settings_aspect_names[ASPECTS] = { "3:4", "pixels" };
const char *const settings_scaling_names[SCALINGS] = { "fit", "integer", "stretch" };
const char *const settings_crt_names[4] = { "off", "scanlines", "arcade", "pvm" };
const char *const settings_recording_names[RECORDINGS] = { "1080p", "1440p", "board" };
static const char *const sync_names[SYNCS] = { "board", "display" };

/* --- Gun Ball DIP switches (mame gunball -listxml) ----------------------------------------------------------- */

typedef struct { const char *name; uint16_t bits; } dip_val;
typedef struct {
	const char *name;
	uint16_t mask;
	const dip_val *vals;
	int count;
	const char *help;
} dip_def;

static const dip_val dip_lives[] = {
	{ "1", 0x0100 }, { "2", 0x0000 }, { "3", 0x0300 }, { "4", 0x0200 }
};
static const dip_val dip_difficulty[] = {
	{ "easy", 0x0800 }, { "normal", 0x0c00 }, { "hard", 0x0400 }, { "hardest", 0x0000 }
};
static const dip_val dip_players[] = {
	{ "2", 0x2000 }, { "3", 0x0000 }
};
static const dip_val dip_coin_a[] = {
	{ "3 coins 1 credit", 0x0000 }, { "2 coins 1 credit", 0x0001 },
	{ "1 coin 1 credit",  0x0007 }, { "1 coin 2 credits", 0x0006 },
	{ "1 coin 3 credits", 0x0005 }, { "1 coin 4 credits", 0x0004 },
	{ "1 coin 5 credits", 0x0003 }, { "1 coin 6 credits", 0x0002 }
};
static const dip_val dip_coin_b[] = {
	{ "3 coins 1 credit", 0x0000 }, { "2 coins 1 credit", 0x0008 },
	{ "1 coin 1 credit",  0x0038 }, { "1 coin 2 credits", 0x0030 },
	{ "1 coin 3 credits", 0x0028 }, { "1 coin 4 credits", 0x0020 },
	{ "1 coin 5 credits", 0x0018 }, { "1 coin 6 credits", 0x0010 }
};
static const dip_val dip_demo_sounds[]   = { { "on",  0x0000 }, { "off", 0x8000 } };
static const dip_val dip_flip_screen[]   = { { "off", 0x0040 }, { "on",  0x0000 } };
static const dip_val dip_two_credits[]   = { { "off", 0x0080 }, { "on",  0x0000 } };
static const dip_val dip_split_chutes[]  = { { "off", 0x1000 }, { "on",  0x0000 } };
static const dip_val dip_shot_to_start[] = { { "off", 0x4000 }, { "on",  0x0000 } };

#define DIP(n, m, v, h) { n, m, v, (int)(sizeof(v) / sizeof(v[0])), h }
static const dip_def dips[] = {
	DIP("lives",          0x0300, dip_lives,         "STARTING LIVES PER CREDIT (1, 2, 3 OR 4). TAKES EFFECT ON RESET."),
	DIP("difficulty",     0x0c00, dip_difficulty,    "GAME DIFFICULTY: EASY, NORMAL, HARD OR HARDEST."),
	DIP("players",        0x2000, dip_players,       "CABINET MODE: 2 OR 3 SIMULTANEOUS PLAYERS. TAKES EFFECT ON RESET."),
	DIP("coin_a",         0x0007, dip_coin_a,        "COIN SLOT A COINAGE."),
	DIP("coin_b",         0x0038, dip_coin_b,        "COIN SLOT B COINAGE."),
	DIP("two_credits",    0x0080, dip_two_credits,   "2 CREDITS TO START, 1 CREDIT TO CONTINUE."),
	DIP("split_chutes",   0x1000, dip_split_chutes,  "SEPARATE COIN CHUTES PER PLAYER."),
	DIP("shot_to_start",  0x4000, dip_shot_to_start, "ALLOW STARTING WITH THE SHOT BUTTON."),
	DIP("demo_sounds",    0x8000, dip_demo_sounds,   "SOUND DURING ATTRACT MODE DEMO."),
	DIP("flip_screen",    0x0040, dip_flip_screen,   "UPSIDE-DOWN CABINET SCREEN FLIP."),
};
#define DIP_COUNT ((int)(sizeof(dips) / sizeof(dips[0])))

static int dip_index(const settings *s, int i)
{
	for (int v = 0; v < dips[i].count; v++)
		if ((s->dsw & dips[i].mask) == dips[i].vals[v].bits)
			return v;
	return -1;
}

int settings_dip_count(void) { return DIP_COUNT; }
const char *settings_dip_name(int dip) { return dips[dip].name; }
const char *settings_dip_help(int dip) { return dips[dip].help; }

const char *settings_dip_value(const settings *s, int dip)
{
	const int idx = dip_index(s, dip);
	return idx < 0 ? "?" : dips[dip].vals[idx].name;
}

void settings_dip_step(settings *s, int dip, int direction)
{
	const int cnt = dips[dip].count;
	int idx = dip_index(s, dip);
	idx = idx < 0 ? 0 : (idx + direction + cnt) % cnt;
	s->dsw = (uint16_t)((s->dsw & ~dips[dip].mask) | dips[dip].vals[idx].bits);
}

/* --- Defaults ------------------------------------------------------------------------------------------------ */

static void set_keys(SDL_Scancode *slot, SDL_Scancode a, SDL_Scancode b)
{
	for (int i = 0; i < BINDINGS_MAX; i++)
		slot[i] = SDL_SCANCODE_UNKNOWN;
	slot[0] = a;
	slot[1] = b;
}

static void set_pads(pad_input *slot, int a, int b)
{
	for (int i = 0; i < BINDINGS_MAX; i++)
		slot[i].kind = PAD_NONE, slot[i].index = 0;
	if (a >= 0) slot[0].kind = PAD_BUTTON, slot[0].index = a;
	if (b >= 0) slot[1].kind = PAD_BUTTON, slot[1].index = b;
}

void settings_defaults(settings *s)
{
	memset(s, 0, sizeof(*s));
	s->dsw = 0x7fffu; /* MAME default: 3 lives, Normal, 2P, 1C/1Cr, Demo Sounds ON */
	s->accuracy = GB_ACCURACY_MAME;
	s->keep_high_scores = true;
	s->keep_replays = true;
	s->check_updates = true;
	s->speedrun_timer = true;

	s->scale = 3;
	s->fullscreen = false;
	s->aspect = ASPECT_MONITOR;
	s->scaling = SCALING_FIT;
	s->smooth = false;
	s->crt = 0;
	s->recording = RECORD_1080;
	s->vsync = true;
	s->panels = true;
	s->sync = SYNC_BOARD;

	s->sound = true;
	s->volume = 100;
	s->latency = 50;
	s->left_stick = true;
	s->stick_dead = 30;

	/* Player 1: MAME defaults + Z/X */
	set_keys(s->keys[ACTION_P1_UP],    SDL_SCANCODE_UP, 0);
	set_keys(s->keys[ACTION_P1_DOWN],  SDL_SCANCODE_DOWN, 0);
	set_keys(s->keys[ACTION_P1_LEFT],  SDL_SCANCODE_LEFT, 0);
	set_keys(s->keys[ACTION_P1_RIGHT], SDL_SCANCODE_RIGHT, 0);
	set_keys(s->keys[ACTION_P1_SHOT],  SDL_SCANCODE_LCTRL, SDL_SCANCODE_Z);
	set_keys(s->keys[ACTION_P1_BALL],  SDL_SCANCODE_LALT,  SDL_SCANCODE_X);
	set_keys(s->keys[ACTION_P1_START], SDL_SCANCODE_1, 0);
	set_keys(s->keys[ACTION_COIN1],    SDL_SCANCODE_5, 0);

	/* Player 2: MAME defaults */
	set_keys(s->keys[ACTION_P2_UP],    SDL_SCANCODE_R, 0);
	set_keys(s->keys[ACTION_P2_DOWN],  SDL_SCANCODE_F, 0);
	set_keys(s->keys[ACTION_P2_LEFT],  SDL_SCANCODE_D, 0);
	set_keys(s->keys[ACTION_P2_RIGHT], SDL_SCANCODE_G, 0);
	set_keys(s->keys[ACTION_P2_SHOT],  SDL_SCANCODE_A, 0);
	set_keys(s->keys[ACTION_P2_BALL],  SDL_SCANCODE_S, 0);
	set_keys(s->keys[ACTION_P2_START], SDL_SCANCODE_2, 0);
	set_keys(s->keys[ACTION_COIN2],    SDL_SCANCODE_6, 0);

	/* Player 3: IJKL + U/O + 7 (coin 3) */
	set_keys(s->keys[ACTION_P3_UP],    SDL_SCANCODE_I, 0);
	set_keys(s->keys[ACTION_P3_DOWN],  SDL_SCANCODE_K, 0);
	set_keys(s->keys[ACTION_P3_LEFT],  SDL_SCANCODE_J, 0);
	set_keys(s->keys[ACTION_P3_RIGHT], SDL_SCANCODE_L, 0);
	set_keys(s->keys[ACTION_P3_SHOT],  SDL_SCANCODE_U, 0);
	set_keys(s->keys[ACTION_P3_BALL],  SDL_SCANCODE_O, 0);
	set_keys(s->keys[ACTION_COIN3],    SDL_SCANCODE_7, 0);

	set_keys(s->keys[ACTION_SERVICE],  SDL_SCANCODE_9, 0);

	/* Hotkeys */
	set_keys(s->hot_keys[HOTKEY_MENU],       SDL_SCANCODE_ESCAPE, SDL_SCANCODE_F1);
	set_keys(s->hot_keys[HOTKEY_PAUSE],      SDL_SCANCODE_P, SDL_SCANCODE_PAUSE);
	set_keys(s->hot_keys[HOTKEY_SAVE_STATE], SDL_SCANCODE_F5, 0);
	set_keys(s->hot_keys[HOTKEY_LOAD_STATE], SDL_SCANCODE_F7, 0);
	set_keys(s->hot_keys[HOTKEY_STATE_SLOT], SDL_SCANCODE_F6, 0);
	set_keys(s->hot_keys[HOTKEY_RESET],      SDL_SCANCODE_F3, 0);
	set_keys(s->hot_keys[HOTKEY_FULLSCREEN], SDL_SCANCODE_F11, 0);
	set_keys(s->hot_keys[HOTKEY_RECORD],     SDL_SCANCODE_F12, 0);
	set_keys(s->hot_keys[HOTKEY_QUIT],       0, 0);
	s->state_slot = 1;

	/* Gamepads (each player uses their own gamepad 0/1/2) */
	for (int p = 0; p < 3; p++)
	{
		const int base = p == 0 ? ACTION_P1_UP : (p == 1 ? ACTION_P2_UP : ACTION_P3_UP);
		set_pads(s->buttons[base + 0], SDL_CONTROLLER_BUTTON_DPAD_UP, -1);
		set_pads(s->buttons[base + 1], SDL_CONTROLLER_BUTTON_DPAD_DOWN, -1);
		set_pads(s->buttons[base + 2], SDL_CONTROLLER_BUTTON_DPAD_LEFT, -1);
		set_pads(s->buttons[base + 3], SDL_CONTROLLER_BUTTON_DPAD_RIGHT, -1);
		set_pads(s->buttons[base + 4], SDL_CONTROLLER_BUTTON_X, SDL_CONTROLLER_BUTTON_B);
		set_pads(s->buttons[base + 5], SDL_CONTROLLER_BUTTON_A, -1);
	}
	set_pads(s->buttons[ACTION_P1_START], SDL_CONTROLLER_BUTTON_START, -1);
	set_pads(s->buttons[ACTION_COIN1],    SDL_CONTROLLER_BUTTON_BACK, -1);
	set_pads(s->buttons[ACTION_P2_START], SDL_CONTROLLER_BUTTON_START, -1);
	set_pads(s->buttons[ACTION_COIN2],    SDL_CONTROLLER_BUTTON_BACK, -1);
	set_pads(s->buttons[ACTION_COIN3],    SDL_CONTROLLER_BUTTON_BACK, SDL_CONTROLLER_BUTTON_START);
	set_pads(s->menu_buttons,             SDL_CONTROLLER_BUTTON_GUIDE, SDL_CONTROLLER_BUTTON_LEFTSHOULDER);
}

/* --- Pad helpers --------------------------------------------------------------------------------------------- */

bool settings_pad_pressed(SDL_GameController *pad, pad_input input)
{
	if (!pad || input.kind == PAD_NONE)
		return false;
	if (input.kind == PAD_BUTTON)
		return SDL_GameControllerGetButton(pad, (SDL_GameControllerButton)input.index) != 0;
	if (input.kind == PAD_TRIGGER)
		return SDL_GameControllerGetAxis(pad, (SDL_GameControllerAxis)input.index) > 10000;
	return false;
}

const char *settings_pad_name(pad_input input)
{
	if (input.kind == PAD_BUTTON)
		return SDL_GameControllerGetStringForButton((SDL_GameControllerButton)input.index);
	if (input.kind == PAD_TRIGGER)
		return SDL_GameControllerGetStringForAxis((SDL_GameControllerAxis)input.index);
	return "";
}

static pad_input parse_pad_token(const char *tok)
{
	pad_input p = { PAD_NONE, 0 };
	const SDL_GameControllerButton b = SDL_GameControllerGetButtonFromString(tok);
	if (b != SDL_CONTROLLER_BUTTON_INVALID)
	{
		p.kind = PAD_BUTTON;
		p.index = (int)b;
		return p;
	}
	const SDL_GameControllerAxis a = SDL_GameControllerGetAxisFromString(tok);
	if (a == SDL_CONTROLLER_AXIS_TRIGGERLEFT || a == SDL_CONTROLLER_AXIS_TRIGGERRIGHT)
	{
		p.kind = PAD_TRIGGER;
		p.index = (int)a;
	}
	return p;
}

/* --- INI parser and writer ----------------------------------------------------------------------------------- */

static char *trim(char *s)
{
	while (*s && isspace((unsigned char)*s)) s++;
	size_t n = strlen(s);
	while (n > 0 && isspace((unsigned char)s[n - 1])) s[--n] = '\0';
	return s;
}

static int ieq(const char *a, const char *b)
{
	while (*a && *b)
	{
		if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
			return 0;
		a++; b++;
	}
	return *a == *b;
}

static int parse_bool(const char *v, bool *out)
{
	if (ieq(v, "1") || ieq(v, "true") || ieq(v, "on") || ieq(v, "yes"))  { *out = true; return 1; }
	if (ieq(v, "0") || ieq(v, "false") || ieq(v, "off") || ieq(v, "no")) { *out = false; return 1; }
	return 0;
}

static int find_choice(const char *v, const char *const *names, int count)
{
	for (int i = 0; i < count; i++)
		if (ieq(v, names[i]))
			return i;
	return -1;
}

static void parse_key_list(const char *val, SDL_Scancode out[BINDINGS_MAX])
{
	for (int i = 0; i < BINDINGS_MAX; i++)
		out[i] = SDL_SCANCODE_UNKNOWN;
	char buf[256];
	snprintf(buf, sizeof(buf), "%s", val);
	int n = 0;
	for (char *p = buf; *p && n < BINDINGS_MAX; )
	{
		char *comma = strchr(p, ',');
		if (comma) *comma = '\0';
		char *tok = trim(p);
		if (*tok)
		{
			const SDL_Scancode sc = SDL_GetScancodeFromName(tok);
			if (sc != SDL_SCANCODE_UNKNOWN)
				out[n++] = sc;
		}
		if (!comma) break;
		p = comma + 1;
	}
}

static void parse_pad_list(const char *val, pad_input out[BINDINGS_MAX])
{
	for (int i = 0; i < BINDINGS_MAX; i++)
		out[i].kind = PAD_NONE, out[i].index = 0;
	char buf[256];
	snprintf(buf, sizeof(buf), "%s", val);
	int n = 0;
	for (char *p = buf; *p && n < BINDINGS_MAX; )
	{
		char *comma = strchr(p, ',');
		if (comma) *comma = '\0';
		char *tok = trim(p);
		if (*tok)
		{
			const pad_input pi = parse_pad_token(tok);
			if (pi.kind != PAD_NONE)
				out[n++] = pi;
		}
		if (!comma) break;
		p = comma + 1;
	}
}

const char *settings_load(settings *s, const char *path, bool *written)
{
	if (written) *written = false;
	FILE *f = fopen(path, "r");
	if (!f)
	{
		const char *err = settings_save(s, path);
		if (!err && written) *written = true;
		return err;
	}

	char section[64] = "";
	char line[512];
	while (fgets(line, sizeof(line), f))
	{
		char *p = trim(line);
		if (*p == '\0' || *p == ';' || *p == '#')
			continue;
		if (*p == '[')
		{
			char *end = strchr(p, ']');
			if (end)
			{
				*end = '\0';
				snprintf(section, sizeof(section), "%s", trim(p + 1));
			}
			continue;
		}
		char *eq = strchr(p, '=');
		if (!eq) continue;
		*eq = '\0';
		char *k = trim(p);
		char *v = trim(eq + 1);

		if (ieq(section, "game"))
		{
			if (ieq(k, "accuracy"))
			{
				if (ieq(v, "mame")) s->accuracy = GB_ACCURACY_MAME;
				else if (ieq(v, "board")) s->accuracy = GB_ACCURACY_BOARD;
			}
			else if (ieq(k, "keep_high_scores")) parse_bool(v, &s->keep_high_scores);
			else if (ieq(k, "keep_replays"))     parse_bool(v, &s->keep_replays);
			else if (ieq(k, "check_updates"))    parse_bool(v, &s->check_updates);
			else if (ieq(k, "speedrun_timer"))   parse_bool(v, &s->speedrun_timer);
			else
			{
				for (int i = 0; i < DIP_COUNT; i++)
				{
					if (!ieq(k, dips[i].name)) continue;
					for (int j = 0; j < dips[i].count; j++)
						if (ieq(v, dips[i].vals[j].name))
							s->dsw = (uint16_t)((s->dsw & ~dips[i].mask) | dips[i].vals[j].bits);
					break;
				}
			}
		}
		else if (ieq(section, "window"))
		{
			if (ieq(k, "scale")) { int n = atoi(v); if (n >= 1 && n <= 8) s->scale = n; }
			else if (ieq(k, "fullscreen")) parse_bool(v, &s->fullscreen);
		}
		else if (ieq(section, "video"))
		{
			int idx;
			if (ieq(k, "aspect") && (idx = find_choice(v, settings_aspect_names, ASPECTS)) >= 0) s->aspect = idx;
			else if (ieq(k, "scaling") && (idx = find_choice(v, settings_scaling_names, SCALINGS)) >= 0) s->scaling = idx;
			else if (ieq(k, "crt") && (idx = find_choice(v, settings_crt_names, 4)) >= 0) s->crt = idx;
			else if (ieq(k, "recording") && (idx = find_choice(v, settings_recording_names, RECORDINGS)) >= 0) s->recording = idx;
			else if (ieq(k, "sync") && (idx = find_choice(v, sync_names, SYNCS)) >= 0) s->sync = idx;
			else if (ieq(k, "smooth")) parse_bool(v, &s->smooth);
			else if (ieq(k, "vsync"))  parse_bool(v, &s->vsync);
			else if (ieq(k, "panels")) parse_bool(v, &s->panels);
		}
		else if (ieq(section, "sound"))
		{
			if (ieq(k, "enabled")) parse_bool(v, &s->sound);
			else if (ieq(k, "volume"))  { int n = atoi(v); if (n >= 0 && n <= 100) s->volume = n; }
			else if (ieq(k, "latency")) { int n = atoi(v); if (n >= 15 && n <= 200) s->latency = n; }
		}
		else if (ieq(section, "files"))
		{
			if (ieq(k, "rom")) snprintf(s->rom, sizeof(s->rom), "%s", v);
		}
		else if (ieq(section, "keyboard"))
		{
			for (int a = 0; a < ACTIONS; a++)
				if (ieq(k, settings_action_names[a])) { parse_key_list(v, s->keys[a]); break; }
			for (int h = 0; h < HOTKEYS; h++)
				if (ieq(k, settings_hotkey_names[h])) { parse_key_list(v, s->hot_keys[h]); break; }
		}
		else if (ieq(section, "gamepad"))
		{
			if (ieq(k, "left_stick")) parse_bool(v, &s->left_stick);
			else if (ieq(k, "stick_deadzone")) { int n = atoi(v); if (n >= 5 && n <= 80) s->stick_dead = n; }
			else if (ieq(k, "menu")) parse_pad_list(v, s->menu_buttons);
			else
			{
				for (int a = 0; a < ACTIONS; a++)
					if (ieq(k, settings_action_names[a])) { parse_pad_list(v, s->buttons[a]); break; }
			}
		}
	}
	fclose(f);
	return NULL;
}

static void write_key_list(FILE *f, const char *name, const SDL_Scancode list[BINDINGS_MAX])
{
	fprintf(f, "%s = ", name);
	int first = 1;
	for (int i = 0; i < BINDINGS_MAX; i++)
	{
		if (list[i] == SDL_SCANCODE_UNKNOWN) continue;
		const char *kn = SDL_GetScancodeName(list[i]);
		if (kn && *kn) { fprintf(f, "%s%s", first ? "" : ", ", kn); first = 0; }
	}
	fprintf(f, "\n");
}

static void write_pad_list(FILE *f, const char *name, const pad_input list[BINDINGS_MAX])
{
	fprintf(f, "%s = ", name);
	int first = 1;
	for (int i = 0; i < BINDINGS_MAX; i++)
	{
		if (list[i].kind == PAD_NONE) continue;
		const char *pn = settings_pad_name(list[i]);
		if (pn && *pn) { fprintf(f, "%s%s", first ? "" : ", ", pn); first = 0; }
	}
	fprintf(f, "\n");
}

const char *settings_save(const settings *s, const char *path)
{
	FILE *f = fopen(path, "w");
	if (!f)
		return "cannot write settings file";

	fprintf(f, "; Gun Ball Recomp settings\n\n");
	fprintf(f, "[game]\n");
	fprintf(f, "accuracy = %s\n", s->accuracy == GB_ACCURACY_BOARD ? "board" : "mame");
	for (int i = 0; i < DIP_COUNT; i++)
		fprintf(f, "%s = %s\n", dips[i].name, settings_dip_value(s, i));
	fprintf(f, "keep_high_scores = %s\n", s->keep_high_scores ? "on" : "off");
	fprintf(f, "keep_replays = %s\n", s->keep_replays ? "on" : "off");
	fprintf(f, "check_updates = %s\n", s->check_updates ? "on" : "off");
	fprintf(f, "speedrun_timer = %s\n", s->speedrun_timer ? "on" : "off");

	fprintf(f, "\n[window]\n");
	fprintf(f, "scale = %d\n", s->scale);
	fprintf(f, "fullscreen = %s\n", s->fullscreen ? "on" : "off");

	fprintf(f, "\n[video]\n");
	fprintf(f, "aspect = %s\n", settings_aspect_names[s->aspect]);
	fprintf(f, "scaling = %s\n", settings_scaling_names[s->scaling]);
	fprintf(f, "smooth = %s\n", s->smooth ? "on" : "off");
	fprintf(f, "crt = %s\n", settings_crt_names[s->crt]);
	fprintf(f, "recording = %s\n", settings_recording_names[s->recording]);
	fprintf(f, "vsync = %s\n", s->vsync ? "on" : "off");
	fprintf(f, "panels = %s\n", s->panels ? "on" : "off");
	fprintf(f, "sync = %s\n", sync_names[s->sync]);

	fprintf(f, "\n[sound]\n");
	fprintf(f, "enabled = %s\n", s->sound ? "on" : "off");
	fprintf(f, "volume = %d\n", s->volume);
	fprintf(f, "latency = %d\n", s->latency);

	fprintf(f, "\n[files]\n");
	fprintf(f, "rom = %s\n", s->rom);

	fprintf(f, "\n[keyboard]\n");
	for (int a = 0; a < ACTIONS; a++)
		write_key_list(f, settings_action_names[a], s->keys[a]);
	for (int h = 0; h < HOTKEYS; h++)
		write_key_list(f, settings_hotkey_names[h], s->hot_keys[h]);

	fprintf(f, "\n[gamepad]\n");
	fprintf(f, "left_stick = %s\n", s->left_stick ? "on" : "off");
	fprintf(f, "stick_deadzone = %d\n", s->stick_dead);
	write_pad_list(f, "menu", s->menu_buttons);
	for (int a = 0; a < ACTIONS; a++)
		write_pad_list(f, settings_action_names[a], s->buttons[a]);

	fclose(f);
	return NULL;
}
