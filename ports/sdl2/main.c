/*
    Name:        main.c
    Description: Gun Ball Recomp — native SDL2 PC port: vertical 240x320 (ROT270) display, TATE CRT,
                 3-player keyboard & gamepad controls, stereo 55.937 kHz -> 48 kHz resampled audio,
                 live side HUD gadgets in Gun Ball's 8x8 ROM font, in-game menu, gunball.ini,
                 ROM drag-and-drop, replays, high score persistence, and lossless AVI recording
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
    After Makaimura Recomp's ports/sdl2/main.c (BSD-3-Clause), built for Gun Ball's DECO-16 vertical board.
*/
#include <SDL.h>

#include "audio_out.h"
#include "crt.h"
#include "hud.h"
#include "menu.h"
#include "recorder.h"
#include "replays.h"
#include "rom_drop.h"
#include "settings.h"
#include "speedrun.h"
#include "updater.h"
#include "view.h"

#include "gunball/board.h"
#include "gunball/inflate.h"
#include "gunball/program.h"
#include "gunball/rom_set.h"
#include "gunball/sound.h"
#include "gunball/state.h"
#include "gunball/video.h"

#ifdef _WIN32
#include <direct.h>
#define MKDIR(p) _mkdir(p)
#else
#include <sys/stat.h>
#define MKDIR(p) mkdir(p, 0755)
#endif

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define FRAME_RATE 58.0
#define UPRIGHT_W  GB_SCREEN_HEIGHT  /* 240 */
#define UPRIGHT_H  GB_SCREEN_WIDTH   /* 320 */

#ifndef GUNBALL_VERSION
#define GUNBALL_VERSION "0.1.0"
#endif
#define WINDOW_TITLE "Gun Ball Recomp v" GUNBALL_VERSION
#define UPDATE_REPOSITORY "alexgbor/GunBall-Recomp"
#ifdef _WIN32
#define UPDATE_PACKAGE "-win64.zip"
#else
#define UPDATE_PACKAGE "-linux-x86_64.tar.gz"
#endif

static settings options;
static char base_dir[1024];
static char base_dir_sep[1024];
static char settings_path[1024];
static char replays_dir[1024];
static char states_dir[1024];
static char hiscore_path[1024];
static gb_input_log state_log;
static uint32_t program_crc;
static int update_restart;
static int update_test;

static gb_rom_set rom_set;
static gb_video video;
static gb_sound sound_board;

static SDL_Window *window;
static SDL_Renderer *renderer;
static SDL_Texture *tex_game;       /* 240 x 320 upright */
static SDL_Texture *tex_prescale;   /* sharp integer prescaled */
static int prescale_w, prescale_h;
static SDL_Texture *tex_crt;        /* TATE CRT destination texture */
static uint32_t *crt_pixels;
static int crt_w, crt_h;
static SDL_Texture *tex_panels[2];  /* HUD_W x HUD_H side panels */
static uint32_t panel_pixels[2][HUD_W * HUD_H];

static uint32_t raw_pixels[GB_SCREEN_WIDTH * GB_SCREEN_HEIGHT];      /* 320 x 240 from gb_video_render */
static uint32_t upright_pixels[UPRIGHT_W * UPRIGHT_H];               /* 240 x 320 ROT270 CCW */
static uint32_t menu_pixels[UPRIGHT_W * UPRIGHT_H];

static SDL_GameController *pads[3];
static int sound_active;
static int paused, menu_shown, reset_requested, quit_requested;
static int display_sync;
static double speed = 1.0;

static uint64_t current_frame;
static uint8_t lost_ring[60];
static uint32_t lost_frames_total;
static uint32_t irqs_this_frame;
static bool irq_seen_yet;
static Uint64 fps_since;
static int fps_frames;
static double measured_fps = FRAME_RATE;
static char notice_text[64];
static int notice_frames;

/* CLI options */
static long frames_to_run = -1;
static long shot_frame = -1;
static const char *shot_path;
static int hidden;
static long menu_frame = -1;
static const char *menu_keys;
static int crt_override = -1;
static int accuracy_override = -1;
static int practice_stage_cli = 0; /* 1..5 when --practice N is passed */
static int no_sound_flag;
static const char *record_path;

/* Input scripts & replays */
typedef struct { long frame; char port[16]; uint16_t value; } script_entry;
static script_entry *script;
static int script_count, script_next;
static int replay_playing;
static char replay_names[MENU_REPLAYS][REPLAY_NAME];
static int replay_count;

/* Live replay capture */
static FILE *rep_file;
static char rep_temp_path[1024];
static uint64_t rep_start_frame;
static uint16_t rep_last_in = 0xffffu, rep_last_sys = 0xfff7u, rep_last_dsw3 = 0xffffu;
static bool was_playing_rep;

/* High score persistence (top score at 0xFF8008, 4 bytes BCD / 10) */
static uint8_t saved_hiscore[4];
static bool has_saved_hiscore, hiscore_applied;

/* --- Callbacks ----------------------------------------------------------------------------------------------- */

static void on_irq6(uint32_t index, uint64_t cycle)
{
	(void)index;
	(void)cycle;
	irqs_this_frame++;
	irq_seen_yet = true;
}

static void on_sound_latch(uint8_t value, uint64_t c68k)
{
	gb_sound_latch_68k(&sound_board, value, c68k);
}

static void on_sound_sample(void *ctx, int16_t left, int16_t right)
{
	(void)ctx;
	if (sound_active)
		audio_out_sample(left, right);
	if (recorder_on())
		recorder_audio_sample(left, right);
}

static void show_notice(const char *msg)
{
	snprintf(notice_text, sizeof(notice_text), "%s", msg);
	notice_frames = 120;
}

/* --- High score persistence ---------------------------------------------------------------------------------- */

static void hiscore_load_file(void)
{
	has_saved_hiscore = false;
	FILE *f = fopen(hiscore_path, "rb");
	if (!f) return;
	if (fread(saved_hiscore, 1, 4, f) == 4)
		has_saved_hiscore = true;
	fclose(f);
}

static void hiscore_save_file(const uint8_t score[4])
{
	FILE *f = fopen(hiscore_path, "wb");
	if (!f) return;
	fwrite(score, 1, 4, f);
	fclose(f);
	memcpy(saved_hiscore, score, 4);
	has_saved_hiscore = true;
}

static void hiscore_tick(void)
{
	if (!options.keep_high_scores || replay_playing || script)
		return;
	uint8_t cur[4];
	for (int i = 0; i < 4; i++)
		cur[i] = *(const uint8_t *)gb_work_ram_at(0xFF803Au + (uint32_t)i, 1u);
	const uint8_t def[4] = { 0x00, 0x10, 0x00, 0x00 }; /* default 1,000,000 ($01000000) */
	if (!hiscore_applied)
	{
		if (memcmp(cur, def, 4) == 0)
		{
			hiscore_applied = true;
			if (has_saved_hiscore && memcmp(saved_hiscore, def, 4) > 0)
			{
				for (int i = 0; i < 4; i++)
					*(uint8_t *)gb_work_ram_at(0xFF803Au + (uint32_t)i, 1u) = saved_hiscore[i];
			}
		}
		return;
	}
	if (memcmp(cur, def, 4) > 0 && (!has_saved_hiscore || memcmp(cur, saved_hiscore, 4) > 0))
		hiscore_save_file(cur);
}

/* --- Input script loader ------------------------------------------------------------------------------------- */

static void free_script(void)
{
	free(script);
	script = NULL;
	script_count = script_next = 0;
	replay_playing = 0;
}

static int load_script(const char *path)
{
	free_script();
	FILE *f = fopen(path, "r");
	if (!f) return 0;
	int cap = 0;
	char line[256];
	while (fgets(line, sizeof(line), f))
	{
		if (line[0] == '#' || line[0] == '\n' || line[0] == '\r') continue;
		long frame;
		char port[16];
		unsigned val;
		if (sscanf(line, "%ld %15s %x", &frame, port, &val) == 3)
		{
			if (script_count == cap)
			{
				cap = cap ? cap * 2 : 64;
				script = (script_entry *)realloc(script, (size_t)cap * sizeof(*script));
			}
			script[script_count].frame = frame;
			snprintf(script[script_count].port, sizeof(script[script_count].port), "%s", port);
			script[script_count].value = (uint16_t)val;
			script_count++;
		}
	}
	fclose(f);
	return 1;
}

static void apply_script_entry(const script_entry *e)
{
	if (strcmp(e->port, "INPUTS") == 0)      gb.inputs = e->value;
	else if (strcmp(e->port, "SYSTEM") == 0) gb.system = e->value;
	else if (strcmp(e->port, "DSW") == 0)    gb.dsw = e->value;
	else if (strcmp(e->port, "DSW3") == 0)   gb.dsw3 = e->value;
}

/* --- Replay list / capture ----------------------------------------------------------------------------------- */

static void refresh_replays_menu(void)
{
	replay_count = replays_list(replays_dir, replay_names, MENU_REPLAYS);
	char labels[MENU_REPLAYS][16], values[MENU_REPLAYS][16];
	for (int i = 0; i < replay_count; i++)
		replays_describe(replay_names[i], labels[i], 16, values[i], 16);
	menu_replays(replay_count, labels, values);
}

static void replay_capture_stop(bool keep)
{
	if (!rep_file) return;
	fclose(rep_file);
	rep_file = NULL;
	if (keep)
	{
		MKDIR(replays_dir);
		time_t now = time(NULL);
		struct tm *tm = localtime(&now);
		const long secs = (long)((current_frame - rep_start_frame) / 58ull);
		char dst[1024];
		snprintf(dst, sizeof(dst), "%s/%04d%02d%02d-%02d%02d%02d-%s-%04ld.inp",
			replays_dir, tm->tm_year + 1900, tm->tm_mon + 1, tm->tm_mday,
			tm->tm_hour, tm->tm_min, tm->tm_sec,
			options.accuracy ? "board" : "mame", secs > 0 ? secs : 1);
		rename(rep_temp_path, dst);
		show_notice("REPLAY SAVED");
	}
	else
	{
		remove(rep_temp_path);
	}
}

static void replay_capture_start(void)
{
	if (rep_file || script || replay_playing || !options.keep_replays) return;
	MKDIR(replays_dir);
	snprintf(rep_temp_path, sizeof(rep_temp_path), "%s/_active.tmp", replays_dir);
	rep_file = fopen(rep_temp_path, "w");
	if (!rep_file) return;
	rep_start_frame = current_frame;
	fprintf(rep_file, "-1 DSW %04X\n", (unsigned)gb.dsw);
	rep_last_in = 0xffffu;
	rep_last_sys = 0xfff7u;
	rep_last_dsw3 = 0xffffu;
}

static void replay_capture_log(void)
{
	if (!rep_file) return;
	if (gb.inputs != rep_last_in)
	{
		fprintf(rep_file, "%llu INPUTS %04X\n", (unsigned long long)current_frame, (unsigned)gb.inputs);
		rep_last_in = gb.inputs;
	}
	if ((gb.system & 0xfff7u) != (rep_last_sys & 0xfff7u))
	{
		fprintf(rep_file, "%llu SYSTEM %04X\n", (unsigned long long)current_frame, (unsigned)(gb.system & 0xfff7u));
		rep_last_sys = gb.system;
	}
	if (gb.dsw3 != rep_last_dsw3)
	{
		fprintf(rep_file, "%llu DSW3 %04X\n", (unsigned long long)current_frame, (unsigned)gb.dsw3);
		rep_last_dsw3 = gb.dsw3;
	}
}

/* --- Board reset --------------------------------------------------------------------------------------------- */

static void reset_board(void)
{
	gb_program_reset();
	gb_sound_reset(&sound_board);
	gb.dsw = options.dsw;
	gb.inputs = GB_INPUTS_IDLE;
	gb.system = GB_SYSTEM_IDLE;
	gb.dsw3 = GB_DSW3_IDLE;
	gb_video_set_accuracy(&video, (gb_accuracy_mode)(accuracy_override >= 0 ? accuracy_override : options.accuracy));
	current_frame = 0;
	lost_frames_total = 0;
	irqs_this_frame = 0;
	irq_seen_yet = false;
	memset(lost_ring, 0, sizeof(lost_ring));
	speedrun_clear();
	hiscore_applied = false;
	was_playing_rep = false;
	if (script)
	{
		script_next = 0;
		while (script_next < script_count && script[script_next].frame < 0)
			apply_script_entry(&script[script_next++]);
	}
	gb_input_log_reset(&state_log, gb.dsw);
}

static void save_state_slot(int slot)
{
	MKDIR(states_dir);
	char p[1024];
	snprintf(p, sizeof(p), "%s/slot%d.state", states_dir, slot);
	const uint32_t acc = (uint32_t)(accuracy_override >= 0 ? accuracy_override : options.accuracy);
	const char *err = gb_state_save(p, &state_log, &sound_board, current_frame, acc, program_crc);
	char msg[48];
	if (err)
		snprintf(msg, sizeof(msg), "SAVE FAILED");
	else
		snprintf(msg, sizeof(msg), "STATE %d SAVED", slot);
	show_notice(msg);
}

static void rotate_raw_to_upright(void);

static void load_state_slot(int slot)
{
	char p[1024];
	snprintf(p, sizeof(p), "%s/slot%d.state", states_dir, slot);
	uint64_t f = 0;
	uint32_t acc = 0;
	const char *err = gb_state_load(p, &state_log, &sound_board, &f, &acc, program_crc);
	char msg[48];
	if (err)
	{
		snprintf(msg, sizeof(msg), "NO STATE %d", slot);
		show_notice(msg);
		return;
	}
	current_frame = f;
	lost_frames_total = 0;
	memset(lost_ring, 0, sizeof(lost_ring));
	speedrun_clear();
	free_script();
	replay_capture_stop(false);
	gb_video_render(&video, raw_pixels, current_frame > 0 ? current_frame - 1u : 0u);
	rotate_raw_to_upright();
	snprintf(msg, sizeof(msg), "STATE %d LOADED", slot);
	show_notice(msg);
}

static uint16_t read_wram16_be(uint32_t addr)
{
	const uint8_t hi = *(const uint8_t *)gb_work_ram_at(addr, 1u);
	const uint8_t lo = *(const uint8_t *)gb_work_ram_at(addr + 1u, 1u);
	return (uint16_t)(((uint16_t)hi << 8) | lo);
}

static uint32_t read_wram32_be(uint32_t addr)
{
	return ((uint32_t)read_wram16_be(addr) << 16) | read_wram16_be(addr + 2u);
}

static void write_wram8(uint32_t addr, uint8_t v)
{
	*(uint8_t *)gb_work_ram_at(addr, 1u) = v;
}

static void write_wram16_be(uint32_t addr, uint16_t v)
{
	write_wram8(addr, (uint8_t)(v >> 8));
	write_wram8(addr + 1u, (uint8_t)(v & 0xffu));
}

static void practice_step_frame(void)
{
	gb_program_run_frame();
	gb_sound_run_until_68k(&sound_board, gb_vblank_cycle(current_frame + 1u));
	current_frame++;
}

static void start_practice(practice_setup ps)
{
	if (ps.stage < 0) ps.stage = 0;
	if (ps.stage >= PRACTICE_STAGES) ps.stage = PRACTICE_STAGES - 1;

	free_script();
	replay_capture_stop(false);
	const int prev_sound = sound_active;
	sound_active = 0;

	reset_board();

	/* Run through boot, insert 2 coins (works for 1C and 2C DIPs), and press Start1+Shot1 (works for 2P/3P/Shot-to-Start) */
	for (int i = 0; i < 2200; i++)
	{
		gb.system = (i >= 900 && i < 906) || (i >= 920 && i < 926) ? (uint16_t)(GB_SYSTEM_IDLE & ~1u) : GB_SYSTEM_IDLE;
		gb.inputs = (i >= 1000 && i < 1006) ? (uint16_t)(GB_INPUTS_IDLE & ~0x0090u) : GB_INPUTS_IDLE;
		gb.dsw3 = GB_DSW3_IDLE;
		practice_step_frame();
		if (i > 1050 && read_wram16_be(0xFEC54Au) != 0 && read_wram32_be(0xFF9060u) == 0x0000E48Eu)
			break;
	}
	gb.inputs = GB_INPUTS_IDLE;
	gb.system = GB_SYSTEM_IDLE;
	gb.dsw3 = GB_DSW3_IDLE;

	if (ps.stage > 0)
	{
		/* Trigger authentic stage-clear transition (func_008D62 increments unk_FEC57E by 4 -> ps.stage * 4) */
		for (int k = 0; k < 2; k++)
			practice_step_frame();
		const uint16_t target_idx = (uint16_t)(ps.stage * 4);
		write_wram16_be(0xFEC57Eu, (uint16_t)((ps.stage - 1) * 4));
		write_wram16_be(0xFEC55Eu, 1u);
		for (int i = 0; i < 3200; i++)
		{
			/* Pulse P1 Shot every 40 frames to breeze through the bonus tally */
			gb.inputs = (i >= 80 && (i % 40) < 6) ? (uint16_t)(GB_INPUTS_IDLE & ~0x0010u) : GB_INPUTS_IDLE;
			practice_step_frame();
			if (read_wram16_be(0xFEC57Eu) == target_idx && read_wram16_be(0xFEC55Eu) == 0)
				break;
		}
		gb.inputs = GB_INPUTS_IDLE;
	}

	/* Let the stage intro fade finish cleanly */
	for (int k = 0; k < 50; k++)
		practice_step_frame();

	/* Reset P1 score to 0 and apply chosen practice lives/balls */
	for (uint32_t k = 0; k < 4; k++)
	{
		write_wram8(0xFF2810u + k, 0u);
		write_wram8(0xFF284Cu + k, 0u);
	}
	if (ps.lives > 0)
		write_wram8(0xFF2803u, (uint8_t)(ps.lives - 1));
	if (ps.balls > 0)
		write_wram8(0xFF2827u, (uint8_t)ps.balls);

	sound_active = prev_sound;
	lost_frames_total = 0;
	memset(lost_ring, 0, sizeof(lost_ring));
	speedrun_clear();
	was_playing_rep = true; /* do not prompt to save practice runs as replays */
	gb_video_render(&video, raw_pixels, current_frame > 0 ? current_frame - 1u : 0u);
	rotate_raw_to_upright();

	char msg[48];
	snprintf(msg, sizeof(msg), "PRACTICE STAGE %d", ps.stage + 1);
	show_notice(msg);
}

/* --- Controls polling (3 players, keyboard + 3 gamepads) ----------------------------------------------------- */

static bool key_action_down(const Uint8 *ks, int action)
{
	for (int i = 0; i < BINDINGS_MAX; i++)
		if (options.keys[action][i] != SDL_SCANCODE_UNKNOWN && ks[options.keys[action][i]])
			return true;
	return false;
}

static bool pad_action_down(int pad_idx, int action)
{
	SDL_GameController *pad = pads[pad_idx];
	if (!pad) return false;
	for (int i = 0; i < BINDINGS_MAX; i++)
		if (settings_pad_pressed(pad, options.buttons[action][i]))
			return true;
	if (options.left_stick)
	{
		const int dead = options.stick_dead * 32767 / 100;
		const int base = pad_idx == 0 ? ACTION_P1_UP : (pad_idx == 1 ? ACTION_P2_UP : ACTION_P3_UP);
		const Sint16 ax = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX);
		const Sint16 ay = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY);
		if (action == base + 0 && ay < -dead) return true;
		if (action == base + 1 && ay >  dead) return true;
		if (action == base + 2 && ax < -dead) return true;
		if (action == base + 3 && ax >  dead) return true;
	}
	return false;
}

static bool action_pressed(const Uint8 *ks, int pad_idx, int action)
{
	return key_action_down(ks, action) || pad_action_down(pad_idx, action);
}

static void poll_live_inputs(void)
{
	const Uint8 *ks = SDL_GetKeyboardState(NULL);
	uint16_t in = GB_INPUTS_IDLE;
	uint16_t sys = GB_SYSTEM_IDLE;
	uint16_t dsw3 = GB_DSW3_IDLE;

	/* Player 1 (INPUTS bits 0..7: U, D, L, R, Shot, Ball, -, Start1) */
	if (action_pressed(ks, 0, ACTION_P1_UP))    in &= ~(1u << 0);
	if (action_pressed(ks, 0, ACTION_P1_DOWN))  in &= ~(1u << 1);
	if (action_pressed(ks, 0, ACTION_P1_LEFT))  in &= ~(1u << 2);
	if (action_pressed(ks, 0, ACTION_P1_RIGHT)) in &= ~(1u << 3);
	if (action_pressed(ks, 0, ACTION_P1_SHOT))  in &= ~(1u << 4);
	if (action_pressed(ks, 0, ACTION_P1_BALL))  in &= ~(1u << 5);
	if (action_pressed(ks, 0, ACTION_P1_START)) in &= ~(1u << 7);

	/* Player 2 (INPUTS bits 8..15: U, D, L, R, Shot, Ball, -, Start2) */
	if (action_pressed(ks, 1, ACTION_P2_UP))    in &= ~(1u << 8);
	if (action_pressed(ks, 1, ACTION_P2_DOWN))  in &= ~(1u << 9);
	if (action_pressed(ks, 1, ACTION_P2_LEFT))  in &= ~(1u << 10);
	if (action_pressed(ks, 1, ACTION_P2_RIGHT)) in &= ~(1u << 11);
	if (action_pressed(ks, 1, ACTION_P2_SHOT))  in &= ~(1u << 12);
	if (action_pressed(ks, 1, ACTION_P2_BALL))  in &= ~(1u << 13);
	if (action_pressed(ks, 1, ACTION_P2_START)) in &= ~(1u << 15);

	/* SYSTEM (active low: Coin1 bit 0, Coin2 bit 1, Service bit 2) */
	if (action_pressed(ks, 0, ACTION_COIN1))   sys &= ~(1u << 0);
	if (action_pressed(ks, 1, ACTION_COIN2))   sys &= ~(1u << 1);
	if (action_pressed(ks, 0, ACTION_SERVICE)) sys &= ~(1u << 2);

	/* Player 3 (DSW3 bits 0..7: U, D, L, R, Shot, Ball, -, Coin3) */
	if (action_pressed(ks, 2, ACTION_P3_UP))    dsw3 &= ~(1u << 0);
	if (action_pressed(ks, 2, ACTION_P3_DOWN))  dsw3 &= ~(1u << 1);
	if (action_pressed(ks, 2, ACTION_P3_LEFT))  dsw3 &= ~(1u << 2);
	if (action_pressed(ks, 2, ACTION_P3_RIGHT)) dsw3 &= ~(1u << 3);
	if (action_pressed(ks, 2, ACTION_P3_SHOT))  dsw3 &= ~(1u << 4);
	if (action_pressed(ks, 2, ACTION_P3_BALL))  dsw3 &= ~(1u << 5);
	if (action_pressed(ks, 2, ACTION_COIN3))    dsw3 &= ~(1u << 7);

	gb.inputs = in;
	gb.system = sys;
	gb.dsw3 = dsw3;
}

static bool is_hotkey(SDL_Scancode sc, int hk)
{
	for (int i = 0; i < BINDINGS_MAX; i++)
		if (options.hot_keys[hk][i] == sc)
			return true;
	return false;
}

static void refresh_gamepads(void)
{
	for (int i = 0; i < 3; i++)
		if (pads[i] && !SDL_GameControllerGetAttached(pads[i]))
		{
			SDL_GameControllerClose(pads[i]);
			pads[i] = NULL;
		}
	const int n = SDL_NumJoysticks();
	for (int j = 0; j < n; j++)
	{
		if (!SDL_IsGameController(j)) continue;
		SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(j);
		int already = 0;
		for (int i = 0; i < 3; i++)
			if (pads[i] && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pads[i])) == id)
				already = 1;
		if (already) continue;
		for (int i = 0; i < 3; i++)
			if (!pads[i]) { pads[i] = SDL_GameControllerOpen(j); break; }
	}
}

/* --- Video presentation (ROT270 CCW + sharp/smooth/CRT + side HUD gadgets) ----------------------------------- */

static void rotate_raw_to_upright(void)
{
	/* ROT270 CCW: raw (320 x 240) -> upright (240 x 320): upright[row=319-x, col=y] = raw[y * 320 + x] */
	for (int y = 0; y < GB_SCREEN_HEIGHT; y++)
	{
		const uint32_t *src = raw_pixels + (size_t)y * GB_SCREEN_WIDTH;
		for (int x = 0; x < GB_SCREEN_WIDTH; x++)
			upright_pixels[(size_t)(GB_SCREEN_WIDTH - 1 - x) * UPRIGHT_W + (size_t)y] = src[x];
	}
}

static double picture_aspect(void)
{
	return options.aspect == ASPECT_MONITOR ? (3.0 / 4.0) : ((double)UPRIGHT_W / (double)UPRIGHT_H);
}

static SDL_Rect picture_rect(int win_w, int win_h)
{
	SDL_Rect r = { 0, 0, win_w, win_h };
	if (options.scaling == SCALING_STRETCH)
		return r;
	const double aspect = picture_aspect();
	int w = 0, h = 0;
	if (options.scaling == SCALING_INTEGER)
	{
		for (int k = win_h / UPRIGHT_H; k >= 1 && !h; k--)
		{
			const int cand_h = UPRIGHT_H * k;
			const int cand_w = (int)lround(cand_h * aspect);
			if (cand_w <= win_w) { h = cand_h; w = cand_w; }
		}
	}
	if (!h)
	{
		if ((double)win_w / aspect <= (double)win_h)
			w = win_w, h = (int)lround((double)win_w / aspect);
		else
			h = win_h, w = (int)lround((double)win_h * aspect);
	}
	r.x = (win_w - w) / 2;
	r.y = (win_h - h) / 2;
	r.w = w;
	r.h = h;
	return r;
}

static view_style current_view_style(void)
{
	view_style vs;
	vs.monitor_aspect = (options.aspect == ASPECT_MONITOR);
	vs.smooth = options.smooth ? 1 : 0;
	vs.crt = crt_override >= 0 ? crt_override : options.crt;
	vs.panels = options.panels ? 1 : 0;
	return vs;
}

static void fill_panels(int for_recording)
{
	hud_info hi;
	memset(&hi, 0, sizeof(hi));
	hi.fps = for_recording ? FRAME_RATE : measured_fps;
	hi.board_mode = (accuracy_override >= 0 ? accuracy_override : options.accuracy) == GB_ACCURACY_BOARD;
	hi.three_players = (gb.dsw & 0x2000u) == 0;
	hi.lost_frames = lost_frames_total;
	uint32_t recent = 0;
	for (int i = 0; i < 60; i++)
	{
		const int idx = (int)((current_frame + (uint64_t)i + 1u) % 60u);
		hi.lost_last[i] = lost_ring[idx];
		recent += lost_ring[idx];
	}
	hi.recent_lost = recent;
	hi.recording = !for_recording && recorder_on() != 0;
	hi.paused = !for_recording && paused != 0;
	hi.replay = replay_playing != 0;
	hi.menu = !for_recording && (menu_shown || (menu_frame >= 0 && (long)current_frame == menu_frame));
	if (hi.menu)
		menu_help(&hi.help_title, &hi.help_text);
	hi.inputs = gb.inputs;
	hi.system = gb.system;
	hi.dsw3 = gb.dsw3;
	const speedrun_view sv = speedrun_get();
	hi.timer = options.speedrun_timer;
	hi.timer_status = sv.status;
	hi.timer_frames = sv.frames;

	static const int hks[HUD_HOTKEYS] = {
		HOTKEY_MENU, HOTKEY_PAUSE, HOTKEY_SAVE_STATE, HOTKEY_LOAD_STATE, HOTKEY_STATE_SLOT, HOTKEY_RESET, HOTKEY_RECORD
	};
	hi.state_slot = options.state_slot;
	for (int i = 0; i < HUD_HOTKEYS; i++)
	{
		const SDL_Scancode sc = options.hot_keys[hks[i]][0];
		const char *nm = sc != SDL_SCANCODE_UNKNOWN ? SDL_GetScancodeName(sc) : "-";
		size_t k = 0;
		for (; nm[k] && k < sizeof(hi.hot_keys[i]) - 1; k++)
			hi.hot_keys[i][k] = (char)toupper((unsigned char)nm[k]);
		hi.hot_keys[i][k] = '\0';
	}

	hud_draw(&video, panel_pixels[0], panel_pixels[1], &hi);
}

static void draw_side_panels(SDL_Rect place, int win_w, int win_h)
{
	const int side_l = place.x;
	const int side_r = win_w - (place.x + place.w);
	if (!options.panels || side_l < 100 || side_r < 100)
		return;

	fill_panels(0);

	const int margin = 12;
	const int avail_w = (side_l < side_r ? side_l : side_r) - 2 * margin;
	const int avail_h = win_h - 2 * margin;
	if (avail_w <= 0 || avail_h <= 0) return;

	const double pa = (double)HUD_W / (double)HUD_H;
	int pw, ph;
	if ((double)avail_w / pa <= (double)avail_h)
		pw = avail_w, ph = (int)lround((double)avail_w / pa);
	else
		ph = avail_h, pw = (int)lround((double)avail_h * pa);

	const int py = (win_h - ph) / 2;
	SDL_Rect rl = { (side_l - pw) / 2, py, pw, ph };
	SDL_Rect rr = { place.x + place.w + (side_r - pw) / 2, py, pw, ph };

	SDL_UpdateTexture(tex_panels[0], NULL, panel_pixels[0], HUD_W * (int)sizeof(uint32_t));
	SDL_UpdateTexture(tex_panels[1], NULL, panel_pixels[1], HUD_W * (int)sizeof(uint32_t));
	SDL_RenderCopy(renderer, tex_panels[0], NULL, &rl);
	SDL_RenderCopy(renderer, tex_panels[1], NULL, &rr);
}

static void save_screenshot(const char *path)
{
	int w = 0, h = 0;
	SDL_GetRendererOutputSize(renderer, &w, &h);
	SDL_Surface *surf = SDL_CreateRGBSurfaceWithFormat(0, w, h, 24, SDL_PIXELFORMAT_RGB24);
	if (!surf) return;
	if (SDL_RenderReadPixels(renderer, NULL, SDL_PIXELFORMAT_RGB24, surf->pixels, surf->pitch) == 0)
		SDL_SaveBMP(surf, path);
	SDL_FreeSurface(surf);
}

static void render_window(const char *capture_path)
{
	int win_w = 0, win_h = 0;
	SDL_GetRendererOutputSize(renderer, &win_w, &win_h);
	const SDL_Rect place = picture_rect(win_w, win_h);
	const int crt_style = crt_override >= 0 ? crt_override : options.crt;
	const bool show_menu_now = menu_shown || (menu_frame >= 0 && (long)current_frame == menu_frame);

	SDL_SetRenderDrawColor(renderer, 6, 9, 18, 255);
	SDL_RenderClear(renderer);

	if (crt_style != CRT_OFF && !show_menu_now && place.w > 0 && place.h > 0)
	{
		if (!tex_crt || crt_w != place.w || crt_h != place.h)
		{
			if (tex_crt) SDL_DestroyTexture(tex_crt);
			free(crt_pixels);
			tex_crt = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, place.w, place.h);
			if (tex_crt) SDL_SetTextureBlendMode(tex_crt, SDL_BLENDMODE_NONE);
			crt_pixels = (uint32_t *)malloc((size_t)place.w * (size_t)place.h * sizeof(uint32_t));
			crt_w = place.w; crt_h = place.h;
		}
		if (tex_crt && crt_pixels)
		{
			crt_render_tate(raw_pixels, GB_SCREEN_WIDTH, GB_SCREEN_HEIGHT, crt_pixels, place.w, place.h, crt_style);
			SDL_UpdateTexture(tex_crt, NULL, crt_pixels, place.w * (int)sizeof(uint32_t));
			SDL_RenderCopy(renderer, tex_crt, NULL, &place);
		}
	}
	else
	{
		uint32_t *src = upright_pixels;
		if (show_menu_now)
		{
			memcpy(menu_pixels, upright_pixels, sizeof(menu_pixels));
			menu_draw(&video, menu_pixels, &options);
			src = menu_pixels;
		}
		else if (notice_frames > 0)
		{
			memcpy(menu_pixels, upright_pixels, sizeof(menu_pixels));
			menu_draw_notice(&video, menu_pixels, notice_text);
			src = menu_pixels;
		}
		SDL_UpdateTexture(tex_game, NULL, src, UPRIGHT_W * (int)sizeof(uint32_t));
		if (options.smooth)
		{
			SDL_SetTextureScaleMode(tex_game, SDL_ScaleModeLinear);
			SDL_RenderCopy(renderer, tex_game, NULL, &place);
		}
		else
		{
			/* Sharp pixels: integer prescale first, then smooth to final destination */
			int k = place.h / UPRIGHT_H;
			if (k < 1) k = 1;
			if (k > 6) k = 6;
			const int pw = UPRIGHT_W * k, ph = UPRIGHT_H * k;
			if (!tex_prescale || prescale_w != pw || prescale_h != ph)
			{
				if (tex_prescale) SDL_DestroyTexture(tex_prescale);
				tex_prescale = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
					SDL_TEXTUREACCESS_TARGET, pw, ph);
				if (tex_prescale)
				{
					SDL_SetTextureBlendMode(tex_prescale, SDL_BLENDMODE_NONE);
					SDL_SetTextureScaleMode(tex_prescale, SDL_ScaleModeLinear);
				}
				prescale_w = pw; prescale_h = ph;
			}
			SDL_SetTextureScaleMode(tex_game, SDL_ScaleModeNearest);
			if (tex_prescale)
			{
				SDL_SetRenderTarget(renderer, tex_prescale);
				SDL_RenderCopy(renderer, tex_game, NULL, NULL);
				SDL_SetRenderTarget(renderer, NULL);
				SDL_RenderCopy(renderer, tex_prescale, NULL, &place);
			}
			else
			{
				SDL_RenderCopy(renderer, tex_game, NULL, &place);
			}
		}
	}

	draw_side_panels(place, win_w, win_h);
	if (capture_path)
		save_screenshot(capture_path);
	SDL_RenderPresent(renderer);
}

/* --- ROM set discovery --------------------------------------------------------------------------------------- */

static bool find_roms(const char *cli_rom)
{
	if (gb_rom_set_init(&rom_set) != 0)
		return false;
	const char *places[8];
	int n = 0;
	char p_rom[1024], p_up2[1024];
	if (cli_rom && cli_rom[0]) places[n++] = cli_rom;
	if (options.rom[0]) places[n++] = options.rom;
	places[n++] = base_dir;
	snprintf(p_rom, sizeof(p_rom), "%s/rom", base_dir);
	places[n++] = p_rom;
	snprintf(p_up2, sizeof(p_up2), "%s/../../rom", base_dir);
	places[n++] = p_up2;
	places[n++] = "rom";
	places[n++] = ".";

	for (int i = 0; i < n && gb_rom_set_missing(&rom_set, NULL, 0) > 0; i++)
		gb_rom_set_add(&rom_set, places[i]);

	if (gb_rom_set_missing(&rom_set, NULL, 0) > 0)
	{
		if (hidden)
		{
			char miss[512];
			gb_rom_set_missing(&rom_set, miss, sizeof(miss));
			fprintf(stderr, "gunball: missing ROM files: %s\n", miss);
			return false;
		}
		char dropped_folder[512] = "";
		if (!rom_drop_screen(&rom_set, p_rom, dropped_folder, sizeof(dropped_folder)))
			return false;
		if (dropped_folder[0])
		{
			snprintf(options.rom, sizeof(options.rom), "%s", dropped_folder);
			settings_save(&options, settings_path);
		}
	}
	gb_rom_set_finalize(&rom_set);
	return true;
}

/* --- Main ---------------------------------------------------------------------------------------------------- */

int main(int argc, char **argv)
{
	const char *cli_rom = NULL;
	const char *cli_settings = NULL;
	const char *cli_inputs = NULL;

	for (int i = 1; i < argc; i++)
	{
		if (strcmp(argv[i], "--settings") == 0 && i + 1 < argc) cli_settings = argv[++i];
		else if (strcmp(argv[i], "--frames") == 0 && i + 1 < argc) frames_to_run = atol(argv[++i]);
		else if (strcmp(argv[i], "--hidden") == 0) hidden = 1;
		else if (strcmp(argv[i], "--no-sound") == 0) no_sound_flag = 1;
		else if (strcmp(argv[i], "--inputs") == 0 && i + 1 < argc) cli_inputs = argv[++i];
		else if (strcmp(argv[i], "--shot") == 0 && i + 2 < argc) { shot_frame = atol(argv[++i]); shot_path = argv[++i]; hidden = 1; }
		else if (strcmp(argv[i], "--menu") == 0 && i + 1 < argc) menu_frame = atol(argv[++i]);
		else if (strcmp(argv[i], "--menu-keys") == 0 && i + 1 < argc) menu_keys = argv[++i];
		else if (strcmp(argv[i], "--record") == 0 && i + 1 < argc) record_path = argv[++i];
		else if (strcmp(argv[i], "--practice") == 0 && i + 1 < argc) practice_stage_cli = atoi(argv[++i]);
		else if (strcmp(argv[i], "--update-test") == 0) update_test = 1;
		else if (strcmp(argv[i], "--accuracy") == 0 && i + 1 < argc)
		{
			const char *m = argv[++i];
			accuracy_override = (strcmp(m, "board") == 0) ? GB_ACCURACY_BOARD : GB_ACCURACY_MAME;
		}
		else if (strcmp(argv[i], "--crt") == 0 && i + 1 < argc)
		{
			const char *c = argv[++i];
			for (int k = 0; k < CRT_STYLES; k++)
				if (strcmp(c, settings_crt_names[k]) == 0) crt_override = k;
		}
		else if (argv[i][0] != '-') cli_rom = argv[i];
	}

	if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) != 0)
	{
		fprintf(stderr, "gunball: SDL_Init failed: %s\n", SDL_GetError());
		return 1;
	}

	char *sdl_base = SDL_GetBasePath();
	if (sdl_base)
	{
		snprintf(base_dir, sizeof(base_dir), "%s", sdl_base);
		SDL_free(sdl_base);
		size_t n = strlen(base_dir);
		while (n > 1 && (base_dir[n - 1] == '/' || base_dir[n - 1] == '\\'))
			base_dir[--n] = '\0';
	}
	else
	{
		snprintf(base_dir, sizeof(base_dir), ".");
	}

	snprintf(base_dir_sep, sizeof(base_dir_sep), "%s%c", base_dir,
#ifdef _WIN32
		'\\'
#else
		'/'
#endif
	);
	updater_cleanup(base_dir_sep);

	snprintf(settings_path, sizeof(settings_path), "%s", cli_settings ? cli_settings : "");
	if (!settings_path[0])
		snprintf(settings_path, sizeof(settings_path), "%s/gunball.ini", base_dir);
	snprintf(replays_dir, sizeof(replays_dir), "%s/replays", base_dir);
	snprintf(states_dir, sizeof(states_dir), "%s/states", base_dir);
	snprintf(hiscore_path, sizeof(hiscore_path), "%s/gunball.hi", base_dir);
	gb_input_log_init(&state_log);

	settings_defaults(&options);
	bool wrote_ini = false;
	settings_load(&options, settings_path, &wrote_ini);
	hiscore_load_file();

	if (!hidden && (options.check_updates || update_test))
		updater_check(base_dir_sep, UPDATE_REPOSITORY, UPDATE_PACKAGE, update_test ? "0.0.0" : GUNBALL_VERSION);

	if (!find_roms(cli_rom))
	{
		gb_rom_set_free(&rom_set);
		SDL_Quit();
		return 1;
	}

	const gb_gfx_roms gfx = gb_rom_set_gfx(&rom_set);
	const gb_sound_roms sroms = gb_rom_set_sound(&rom_set);
	if (gb_video_init(&video, &gfx) != 0)
	{
		fprintf(stderr, "gunball: failed to initialize video\n");
		gb_rom_set_free(&rom_set);
		SDL_Quit();
		return 1;
	}
	gb_sound_init(&sound_board, &sroms);
	sound_board.on_sample = on_sound_sample;
	gb.sound_latch = on_sound_latch;
	gb_program_on_irq = on_irq6;

	const char *err = gb_program_start(rom_set.maincpu);
	program_crc = gb_crc32(rom_set.maincpu, GB_PROGRAM_SIZE);
	if (err)
	{
		fprintf(stderr, "gunball: %s\n", err);
		gb_video_free(&video);
		gb_rom_set_free(&rom_set);
		SDL_Quit();
		return 1;
	}

	if (cli_inputs && !load_script(cli_inputs))
	{
		fprintf(stderr, "gunball: cannot read %s\n", cli_inputs);
		gb_video_free(&video);
		gb_rom_set_free(&rom_set);
		SDL_Quit();
		return 1;
	}

	/* Window size: 1280x720 wide by default with side panels, or 240*scale x 320*scale without panels */
	const int init_w = options.panels ? 1280 : (UPRIGHT_W * options.scale);
	const int init_h = options.panels ? 720  : (UPRIGHT_H * options.scale);
	Uint32 win_flags = SDL_WINDOW_RESIZABLE | (hidden ? SDL_WINDOW_HIDDEN : SDL_WINDOW_SHOWN);
	if (!hidden && options.fullscreen) win_flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;

	window = SDL_CreateWindow(WINDOW_TITLE, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, init_w, init_h, win_flags);
	if (!window)
	{
		fprintf(stderr, "gunball: SDL_CreateWindow failed: %s\n", SDL_GetError());
		gb_video_free(&video);
		gb_rom_set_free(&rom_set);
		SDL_Quit();
		return 1;
	}

	Uint32 ren_flags = SDL_RENDERER_ACCELERATED | SDL_RENDERER_TARGETTEXTURE;
	if (!hidden && options.vsync) ren_flags |= SDL_RENDERER_PRESENTVSYNC;
	renderer = SDL_CreateRenderer(window, -1, ren_flags);
	if (!renderer)
		renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE | SDL_RENDERER_TARGETTEXTURE);
	if (!renderer)
	{
		fprintf(stderr, "gunball: SDL_CreateRenderer failed: %s\n", SDL_GetError());
		SDL_DestroyWindow(window);
		gb_video_free(&video);
		gb_rom_set_free(&rom_set);
		SDL_Quit();
		return 1;
	}

	tex_game = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, UPRIGHT_W, UPRIGHT_H);
	tex_panels[0] = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, HUD_W, HUD_H);
	tex_panels[1] = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, HUD_W, HUD_H);
	SDL_SetTextureBlendMode(tex_game, SDL_BLENDMODE_NONE);
	SDL_SetTextureBlendMode(tex_panels[0], SDL_BLENDMODE_NONE);
	SDL_SetTextureBlendMode(tex_panels[1], SDL_BLENDMODE_NONE);
	SDL_SetTextureScaleMode(tex_panels[0], SDL_ScaleModeLinear);
	SDL_SetTextureScaleMode(tex_panels[1], SDL_ScaleModeLinear);

	SDL_DisplayMode dm;
	if (!hidden && options.sync == SYNC_DISPLAY && options.vsync && SDL_GetCurrentDisplayMode(0, &dm) == 0 && dm.refresh_rate > 0)
	{
		display_sync = 1;
		speed = (double)dm.refresh_rate / FRAME_RATE;
	}

	if (!hidden && !no_sound_flag && options.sound)
		sound_active = audio_out_open(options.volume, options.latency);

	if (record_path)
	{
		const view_style vs = current_view_style();
		const int rh = options.recording == RECORD_1440 ? 1440 : 1080;
		char why[160] = "";
		if (!recorder_open(record_path, rh, &vs, why, sizeof(why)))
			fprintf(stderr, "gunball: cannot record %s: %s\n", record_path, why[0] ? why : "error");
	}

	refresh_gamepads();
	reset_board();
	if (practice_stage_cli >= 1 && practice_stage_cli <= PRACTICE_STAGES)
	{
		practice_setup ps = { practice_stage_cli - 1, 0, 0 };
		start_practice(ps);
		if (shot_frame >= 0)
			shot_frame = (long)current_frame + shot_frame;
	}

	const Uint64 freq = SDL_GetPerformanceFrequency();
	const double frame_ticks = (double)freq / FRAME_RATE;
	Uint64 next_tick = SDL_GetPerformanceCounter();
	fps_since = next_tick;

	while (!quit_requested)
	{
		SDL_Event ev;
		while (SDL_PollEvent(&ev))
		{
			if (ev.type == SDL_QUIT)
			{
				quit_requested = 1;
				break;
			}
			if (ev.type == SDL_CONTROLLERDEVICEADDED || ev.type == SDL_CONTROLLERDEVICEREMOVED)
			{
				refresh_gamepads();
				continue;
			}

			if (menu_shown)
			{
				int changed = 0;
				const int act = menu_event(&ev, &options, &changed);
				if (changed & MENU_CHANGED_FULLSCREEN)
					SDL_SetWindowFullscreen(window, options.fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
				if (changed & MENU_CHANGED_VOLUME)
					audio_out_volume(options.volume);
				if (changed & MENU_CHANGED_ACCURACY)
					gb_video_set_accuracy(&video, (gb_accuracy_mode)options.accuracy);

				if (act == MENU_RESUME)
				{
					menu_shown = 0;
					audio_out_pause(paused);
					settings_save(&options, settings_path);
				}
				else if (act == MENU_SAVE_STATE)
				{
					save_state_slot(options.state_slot);
					menu_shown = 0;
					audio_out_pause(paused);
				}
				else if (act == MENU_LOAD_STATE)
				{
					load_state_slot(options.state_slot);
					menu_shown = 0;
					paused = 0;
					audio_out_pause(0);
					next_tick = SDL_GetPerformanceCounter();
				}
				else if (act == MENU_PRACTICE)
				{
					start_practice(menu_practice_setup());
					menu_shown = 0;
					paused = 0;
					audio_out_pause(0);
					next_tick = SDL_GetPerformanceCounter();
				}
				else if (act == MENU_RESET)
				{
					menu_shown = 0;
					paused = 0;
					audio_out_pause(0);
					settings_save(&options, settings_path);
					replay_capture_stop(false);
					free_script();
					reset_requested = 1;
				}
				else if (act == MENU_QUIT)
				{
					settings_save(&options, settings_path);
					quit_requested = 1;
				}
				else if (act == MENU_REPLAY)
				{
					const int idx = menu_replay_chosen();
					if (idx >= 0 && idx < replay_count)
					{
						char p[1024];
						snprintf(p, sizeof(p), "%s/%s.inp", replays_dir, replay_names[idx]);
						if (load_script(p))
						{
							replay_playing = 1;
							menu_shown = 0;
							paused = 0;
							audio_out_pause(0);
							reset_requested = 1;
							show_notice("PLAYING REPLAY");
						}
					}
				}
				else if (act == MENU_DELETE_REPLAY)
				{
					const int idx = menu_replay_chosen();
					if (idx >= 0 && idx < replay_count)
					{
						replays_delete(replays_dir, replay_names[idx]);
						refresh_replays_menu();
						menu_show_replays(idx > 0 ? idx - 1 : 0);
					}
				}
				else if (act == MENU_KEEP_REPLAY)
				{
					replay_capture_stop(true);
					menu_shown = 0;
					audio_out_pause(0);
				}
				else if (act == MENU_DROP_REPLAY)
				{
					replay_capture_stop(false);
					menu_shown = 0;
					audio_out_pause(0);
				}
				continue;
			}

			if (ev.type == SDL_KEYDOWN && !ev.key.repeat)
			{
				const SDL_Scancode sc = ev.key.keysym.scancode;
				if (is_hotkey(sc, HOTKEY_MENU))
				{
					refresh_replays_menu();
					menu_open();
					menu_shown = 1;
					audio_out_pause(1);
				}
				else if (is_hotkey(sc, HOTKEY_PAUSE))
				{
					paused = !paused;
					audio_out_pause(paused);
				}
				else if (is_hotkey(sc, HOTKEY_SAVE_STATE))
				{
					save_state_slot(options.state_slot);
				}
				else if (is_hotkey(sc, HOTKEY_LOAD_STATE))
				{
					load_state_slot(options.state_slot);
					next_tick = SDL_GetPerformanceCounter();
				}
				else if (is_hotkey(sc, HOTKEY_STATE_SLOT))
				{
					options.state_slot = (options.state_slot % STATE_SLOTS) + 1;
					char msg[32];
					snprintf(msg, sizeof(msg), "STATE SLOT %d", options.state_slot);
					show_notice(msg);
				}
				else if (is_hotkey(sc, HOTKEY_RESET))
				{
					replay_capture_stop(false);
					free_script();
					reset_requested = 1;
					show_notice("BOARD RESET");
				}
				else if (is_hotkey(sc, HOTKEY_FULLSCREEN))
				{
					options.fullscreen = !options.fullscreen;
					SDL_SetWindowFullscreen(window, options.fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
				}
				else if (is_hotkey(sc, HOTKEY_RECORD))
				{
					if (recorder_on())
					{
						recorder_close();
						show_notice("RECORDING STOPPED");
					}
					else
					{
						time_t now = time(NULL);
						struct tm *tm = localtime(&now);
						const bool avi = (options.recording == RECORD_BOARD);
						const int rh = (options.recording == RECORD_1440) ? 1440 : 1080;
						char p[1024], why[160] = "";
						snprintf(p, sizeof(p), "%s/gunball-%04d%02d%02d-%02d%02d%02d.%s",
							base_dir, tm->tm_year + 1900, tm->tm_mon + 1, tm->tm_mday,
							tm->tm_hour, tm->tm_min, tm->tm_sec, avi ? "avi" : "mp4");
						const view_style vs = current_view_style();
						if (recorder_open(p, rh, &vs, why, sizeof(why)))
							show_notice(avi ? "RECORDING AVI" : (rh >= 1440 ? "RECORDING 1440P" : "RECORDING 1080P"));
						else
							show_notice("CANNOT RECORD");
					}
				}
				else if (is_hotkey(sc, HOTKEY_QUIT))
				{
					quit_requested = 1;
				}
			}
			else if (ev.type == SDL_CONTROLLERBUTTONDOWN)
			{
				for (int i = 0; i < BINDINGS_MAX; i++)
					if (options.menu_buttons[i].kind == PAD_BUTTON && options.menu_buttons[i].index == ev.cbutton.button)
					{
						refresh_replays_menu();
						menu_open();
						menu_shown = 1;
						audio_out_pause(1);
						break;
					}
			}
		}

		if (updater_state() == UPDATER_READY)
		{
			if (updater_install())
			{
				update_restart = 1;
				quit_requested = 1;
			}
			else
			{
				show_notice("UPDATE FAILED");
			}
		}

		if (reset_requested)
		{
			reset_requested = 0;
			reset_board();
			next_tick = SDL_GetPerformanceCounter();
		}

		if (!paused && !menu_shown)
		{
			if (script)
			{
				while (script_next < script_count && script[script_next].frame <= (long)current_frame)
					apply_script_entry(&script[script_next++]);
			}
			else
			{
				poll_live_inputs();
				replay_capture_log();
			}

			gb_input_log_record(&state_log, current_frame, gb.inputs, gb.system, gb.dsw3);
			irqs_this_frame = 0;
			gb_program_run_frame();
			gb_sound_run_until_68k(&sound_board, gb_vblank_cycle(current_frame + 1u));
			gb_video_render(&video, raw_pixels, current_frame);
			rotate_raw_to_upright();

			if (recorder_on())
			{
				const view_style vs = current_view_style();
				if (recorder_is_video() && vs.panels)
					fill_panels(1);
				if (!recorder_frame(raw_pixels, upright_pixels,
					vs.panels ? panel_pixels[0] : NULL, vs.panels ? panel_pixels[1] : NULL, &vs))
				{
					recorder_close();
					show_notice("RECORDING ERROR");
				}
			}
			if (sound_active)
				audio_out_frame(speed);

			/* Slowdown ring buffer: a frame after boot where the 68000 missed VBLANK's IRQ 6 */
			const uint8_t lost = (irq_seen_yet && irqs_this_frame == 0) ? 1u : 0u;
			lost_ring[current_frame % 60u] = lost;
			lost_frames_total += lost;

			/* Speedrun timer, high scores, and replay auto-capture */
			const bool playing = hud_is_playing();
			speedrun_vblank(playing, current_frame);
			hiscore_tick();
			if (playing && !was_playing_rep)
				replay_capture_start();
			else if (!playing && was_playing_rep && rep_file && !hidden)
			{
				menu_ask_keep_replay();
				menu_shown = 1;
				audio_out_pause(1);
			}
			was_playing_rep = playing;

			/* Check CLI --menu N --menu-keys */
			if (menu_frame >= 0 && (long)current_frame == menu_frame)
			{
				refresh_replays_menu();
				menu_open();
				if (menu_keys)
				{
					char buf[256];
					snprintf(buf, sizeof(buf), "%s", menu_keys);
					for (char *p = buf; *p; )
					{
						char *comma = strchr(p, ',');
						if (comma) *comma = '\0';
						SDL_Event kev;
						memset(&kev, 0, sizeof(kev));
						kev.type = SDL_KEYDOWN;
						kev.key.keysym.scancode = SDL_GetScancodeFromName(p);
						int dummy = 0;
						if (kev.key.keysym.scancode != SDL_SCANCODE_UNKNOWN)
							menu_event(&kev, &options, &dummy);
						if (!comma) break;
						p = comma + 1;
					}
				}
			}

			if (notice_frames > 0)
				notice_frames--;

			const char *cap = (shot_frame >= 0 && (long)current_frame == shot_frame) ? shot_path : NULL;
			render_window(cap);

			if (cap)
				quit_requested = 1;

			current_frame++;
			if (frames_to_run >= 0 && (long)current_frame >= frames_to_run)
				quit_requested = 1;

			/* Measure FPS */
			fps_frames++;
			const Uint64 now = SDL_GetPerformanceCounter();
			if (now - fps_since >= freq / 2)
			{
				measured_fps = (double)fps_frames * (double)freq / (double)(now - fps_since);
				fps_frames = 0;
				fps_since = now;
			}

			/* Frame pacing (58 Hz exact unless hidden or display-synced) */
			if (!hidden && !display_sync)
			{
				next_tick += (Uint64)llround(frame_ticks);
				const Uint64 tnow = SDL_GetPerformanceCounter();
				if (next_tick > tnow)
				{
					const double ms = (double)(next_tick - tnow) * 1000.0 / (double)freq;
					if (ms > 2.0) SDL_Delay((Uint32)(ms - 1.0));
					while (SDL_GetPerformanceCounter() < next_tick) {}
				}
				else if ((double)(tnow - next_tick) > frame_ticks * 4.0)
				{
					next_tick = tnow;
				}
			}
		}
		else
		{
			render_window(NULL);
			SDL_Delay(16);
			next_tick = SDL_GetPerformanceCounter();
		}
	}

	replay_capture_stop(false);
	recorder_close();
	audio_out_close();
	settings_save(&options, settings_path);
	gb_input_log_free(&state_log);
	free_script();
	for (int i = 0; i < 3; i++)
		if (pads[i]) SDL_GameControllerClose(pads[i]);
	if (tex_crt) SDL_DestroyTexture(tex_crt);
	free(crt_pixels);
	if (tex_prescale) SDL_DestroyTexture(tex_prescale);
	if (tex_panels[0]) SDL_DestroyTexture(tex_panels[0]);
	if (tex_panels[1]) SDL_DestroyTexture(tex_panels[1]);
	if (tex_game) SDL_DestroyTexture(tex_game);
	SDL_DestroyRenderer(renderer);
	SDL_DestroyWindow(window);
	gb_video_free(&video);
	gb_rom_set_free(&rom_set);
	SDL_Quit();
	if (update_restart)
		updater_restart(argv);
	return 0;
}
