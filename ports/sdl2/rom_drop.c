/*
    Name:        rom_drop.c
    Description: ROM drag-and-drop prompt window with built-in 5x7 font (since the game's ROM font is not loaded yet)
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
*/
#include "rom_drop.h"

#include <SDL.h>

#ifdef _WIN32
#include <direct.h>
#define MKDIR(p) _mkdir(p)
#else
#include <sys/stat.h>
#define MKDIR(p) mkdir(p, 0755)
#endif

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#define DROP_W 640
#define DROP_H 360

/* Minimal built-in 5x7 uppercase + digit bitmap font (no ROM data) */
static const uint8_t FONT5X7[][7] = {
	/* 0-9 */
	{0x0e,0x11,0x13,0x15,0x19,0x11,0x0e}, {0x04,0x0c,0x04,0x04,0x04,0x04,0x0e},
	{0x0e,0x11,0x01,0x06,0x08,0x10,0x1f}, {0x1e,0x01,0x01,0x0e,0x01,0x01,0x1e},
	{0x02,0x06,0x0a,0x12,0x1f,0x02,0x02}, {0x1f,0x10,0x1e,0x01,0x01,0x11,0x0e},
	{0x06,0x08,0x10,0x1e,0x11,0x11,0x0e}, {0x1f,0x01,0x02,0x04,0x08,0x08,0x08},
	{0x0e,0x11,0x11,0x0e,0x11,0x11,0x0e}, {0x0e,0x11,0x11,0x0f,0x01,0x02,0x0c},
	/* A-Z */
	{0x0e,0x11,0x11,0x1f,0x11,0x11,0x11}, {0x1e,0x11,0x11,0x1e,0x11,0x11,0x1e},
	{0x0e,0x11,0x10,0x10,0x10,0x11,0x0e}, {0x1c,0x12,0x11,0x11,0x11,0x12,0x1c},
	{0x1f,0x10,0x10,0x1e,0x10,0x10,0x1f}, {0x1f,0x10,0x10,0x1e,0x10,0x10,0x10},
	{0x0e,0x11,0x10,0x17,0x11,0x11,0x0f}, {0x11,0x11,0x11,0x1f,0x11,0x11,0x11},
	{0x0e,0x04,0x04,0x04,0x04,0x04,0x0e}, {0x07,0x02,0x02,0x02,0x12,0x12,0x0c},
	{0x11,0x12,0x14,0x18,0x14,0x12,0x11}, {0x10,0x10,0x10,0x10,0x10,0x10,0x1f},
	{0x11,0x1b,0x15,0x15,0x11,0x11,0x11}, {0x11,0x19,0x15,0x13,0x11,0x11,0x11},
	{0x0e,0x11,0x11,0x11,0x11,0x11,0x0e}, {0x1e,0x11,0x11,0x1e,0x10,0x10,0x10},
	{0x0e,0x11,0x11,0x11,0x15,0x12,0x0d}, {0x1e,0x11,0x11,0x1e,0x14,0x12,0x11},
	{0x0f,0x10,0x10,0x0e,0x01,0x01,0x1e}, {0x1f,0x04,0x04,0x04,0x04,0x04,0x04},
	{0x11,0x11,0x11,0x11,0x11,0x11,0x0e}, {0x11,0x11,0x11,0x11,0x11,0x0a,0x04},
	{0x11,0x11,0x11,0x15,0x15,0x1b,0x11}, {0x11,0x11,0x0a,0x04,0x0a,0x11,0x11},
	{0x11,0x11,0x0a,0x04,0x04,0x04,0x04}, {0x1f,0x01,0x02,0x04,0x08,0x10,0x1f},
	/* . - / : ( ) */
	{0x00,0x00,0x00,0x00,0x00,0x0c,0x0c}, {0x00,0x00,0x00,0x1f,0x00,0x00,0x00},
	{0x01,0x02,0x02,0x04,0x08,0x08,0x10}, {0x00,0x0c,0x0c,0x00,0x0c,0x0c,0x00},
	{0x02,0x04,0x08,0x08,0x08,0x04,0x02}, {0x08,0x04,0x02,0x02,0x02,0x04,0x08},
};

static const uint8_t *glyph_of(char c)
{
	c = (char)toupper((unsigned char)c);
	if (c >= '0' && c <= '9') return FONT5X7[c - '0'];
	if (c >= 'A' && c <= 'Z') return FONT5X7[10 + (c - 'A')];
	switch (c)
	{
	case '.': return FONT5X7[36];
	case '-': return FONT5X7[37];
	case '/': return FONT5X7[38];
	case ':': return FONT5X7[39];
	case '(': return FONT5X7[40];
	case ')': return FONT5X7[41];
	default:  return NULL;
	}
}

static void draw_text(SDL_Renderer *r, int x, int y, int scale, const char *s, SDL_Color col)
{
	SDL_SetRenderDrawColor(r, col.r, col.g, col.b, 255);
	for (; *s; s++, x += 6 * scale)
	{
		const uint8_t *g = glyph_of(*s);
		if (!g) continue;
		for (int row = 0; row < 7; row++)
			for (int bit = 0; bit < 5; bit++)
				if (g[row] & (0x10 >> bit))
				{
					SDL_Rect rc = { x + bit * scale, y + row * scale, scale, scale };
					SDL_RenderFillRect(r, &rc);
				}
	}
}

static void copy_file(const char *src, const char *dst)
{
	FILE *in = fopen(src, "rb");
	if (!in) return;
	FILE *out = fopen(dst, "wb");
	if (!out) { fclose(in); return; }
	uint8_t buf[16384];
	size_t n;
	while ((n = fread(buf, 1, sizeof(buf), in)) > 0)
		fwrite(buf, 1, n, out);
	fclose(out);
	fclose(in);
}

static int ends_zip(const char *p)
{
	const size_t n = strlen(p);
	return n >= 4 && p[n - 4] == '.' && (p[n - 3] | 0x20) == 'z'
		&& (p[n - 2] | 0x20) == 'i' && (p[n - 1] | 0x20) == 'p';
}

bool rom_drop_screen(gb_rom_set *set, const char *keep_folder, char *folder, size_t folder_size)
{
	if (folder && folder_size) folder[0] = '\0';
	SDL_Window *win = SDL_CreateWindow("Gun Ball Recomp - ROM Set Required",
		SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, DROP_W, DROP_H, SDL_WINDOW_SHOWN);
	if (!win) return false;
	SDL_Renderer *ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
	if (!ren) ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
	if (!ren) { SDL_DestroyWindow(win); return false; }

	SDL_EventState(SDL_DROPFILE, SDL_ENABLE);
	char dropped_zips[8][1024];
	int dropped_count = 0;
	char status[128] = "DROP GUNBALL.ZIP AND NITROBAL.ZIP HERE";
	bool ok = false, running = true;

	while (running)
	{
		SDL_Event ev;
		while (SDL_PollEvent(&ev))
		{
			if (ev.type == SDL_QUIT) running = false;
			else if (ev.type == SDL_KEYDOWN && ev.key.keysym.scancode == SDL_SCANCODE_ESCAPE) running = false;
			else if (ev.type == SDL_DROPFILE)
			{
				const int added = gb_rom_set_add(set, ev.drop.file);
				if (added > 0)
				{
					if (ends_zip(ev.drop.file) && dropped_count < 8)
						snprintf(dropped_zips[dropped_count++], 1024, "%s", ev.drop.file);
					else if (folder && folder_size)
						snprintf(folder, folder_size, "%s", ev.drop.file);
					snprintf(status, sizeof(status), "FOUND %d FILES (%d/%d)",
						added, GB_ROM_FILES - gb_rom_set_missing(set, NULL, 0), GB_ROM_FILES);
				}
				else
				{
					snprintf(status, sizeof(status), "NO NEW GUN BALL ROMS IN DROPPED ITEM");
				}
				SDL_free(ev.drop.file);
				if (gb_rom_set_missing(set, NULL, 0) == 0)
				{
					if (keep_folder && keep_folder[0] && dropped_count > 0)
					{
						MKDIR(keep_folder);
						for (int i = 0; i < dropped_count; i++)
						{
							const char *base = strrchr(dropped_zips[i], '/');
							const char *bs = strrchr(dropped_zips[i], '\\');
							if (bs && (!base || bs > base)) base = bs;
							base = base ? base + 1 : dropped_zips[i];
							char dst[1024];
							snprintf(dst, sizeof(dst), "%s/%s", keep_folder, base);
							copy_file(dropped_zips[i], dst);
						}
					}
					ok = true;
					running = false;
				}
			}
		}

		const int missing = gb_rom_set_missing(set, NULL, 0);
		const int found = GB_ROM_FILES - missing;

		SDL_SetRenderDrawColor(ren, 10, 14, 28, 255);
		SDL_RenderClear(ren);
		SDL_Rect box = { 28, 28, DROP_W - 56, DROP_H - 56 };
		SDL_SetRenderDrawColor(ren, 52, 70, 110, 255);
		SDL_RenderDrawRect(ren, &box);

		draw_text(ren, 48, 52, 3, "GUN BALL RECOMP", (SDL_Color){248, 208, 64, 255});
		draw_text(ren, 48, 102, 2, "MAME ROM SET REQUIRED (NO ROM DATA INCLUDED)", (SDL_Color){160, 175, 205, 255});
		draw_text(ren, 48, 142, 2, "DRAG AND DROP ONTO THIS WINDOW:", (SDL_Color){240, 244, 250, 255});
		draw_text(ren, 64, 174, 2, "- GUNBALL.ZIP  (PROGRAM ROMS)", (SDL_Color){80, 224, 248, 255});
		draw_text(ren, 64, 200, 2, "- NITROBAL.ZIP (GRAPHICS AND SOUND)", (SDL_Color){80, 224, 248, 255});

		char prog[64];
		snprintf(prog, sizeof(prog), "PROGRESS: %d / %d FILES", found, GB_ROM_FILES);
		draw_text(ren, 48, 248, 2, prog, found ? (SDL_Color){92, 224, 120, 255} : (SDL_Color){240, 244, 250, 255});
		draw_text(ren, 48, 286, 2, status, (SDL_Color){248, 208, 64, 255});
		SDL_RenderPresent(ren);
		SDL_Delay(16);
	}

	SDL_DestroyRenderer(ren);
	SDL_DestroyWindow(win);
	return ok;
}
