/*
    Name:        view.c
    Description: CPU window-view compositor for MP4 recordings (view.h)
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
    After Makaimura Recomp's ports/sdl2/view.c (BSD-3-Clause), adapted to Gun Ball's vertical 3:4 TATE display.
*/
#include "view.h"

#include "crt.h"
#include "gunball/video.h"
#include "hud.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define UP_W GB_SCREEN_HEIGHT  /* 240 */
#define UP_H GB_SCREEN_WIDTH   /* 320 */

typedef struct { int a, b, w; } scale_tap;

struct view {
	crt_context *crt;
	scale_tap *cols, *rows;
	int cols_cap, rows_cap;
};

view *view_create(void)
{
	view *v = (view *)calloc(1, sizeof(*v));
	if (v && !(v->crt = crt_create()))
	{
		free(v);
		return NULL;
	}
	return v;
}

void view_destroy(view *v)
{
	if (!v) return;
	crt_destroy(v->crt);
	free(v->cols);
	free(v->rows);
	free(v);
}

static int pic_width(const view_style *style, int height)
{
	const double aspect = style->monitor_aspect ? (3.0 / 4.0) : ((double)UP_W / (double)UP_H);
	return (int)lround((double)height * aspect / 2.0) * 2;
}

int view_width(const view_style *style, int height)
{
	return style->panels ? (int)lround((double)height * 16.0 / 9.0 / 2.0) * 2 : pic_width(style, height);
}

static void make_taps(scale_tap *taps, int from, int times, int to)
{
	const int wide = from * times;
	for (int x = 0; x < to; x++)
	{
		const double u = (x + 0.5) * (double)wide / (double)to - 0.5;
		const int i = (int)floor(u);
		const int a = i < 0 ? 0 : (i >= wide ? wide - 1 : i);
		const int b = i + 1 < 0 ? 0 : (i + 1 >= wide ? wide - 1 : i + 1);
		taps[x].a = a / times;
		taps[x].b = b / times;
		taps[x].w = (taps[x].a == taps[x].b) ? 0 : (int)lround((u - i) * 256.0);
	}
}

static inline uint32_t blend_pix(uint32_t p, uint32_t q, int w)
{
	if (w == 0 || p == q) return p;
	const uint32_t rb = ((((p & 0xff00ffu) * (uint32_t)(256 - w)) + ((q & 0xff00ffu) * (uint32_t)w)) >> 8) & 0xff00ffu;
	const uint32_t g  = ((((p & 0x00ff00u) * (uint32_t)(256 - w)) + ((q & 0x00ff00u) * (uint32_t)w)) >> 8) & 0x00ff00u;
	return 0xff000000u | rb | g;
}

static void scale_rect(view *v, const uint32_t *src, int sw, int sh, int kx, int ky,
	uint32_t *out, int stride, int x0, int y0, int dw, int dh)
{
	if (dw <= 0 || dh <= 0) return;
	if (v->cols_cap < dw)
	{
		free(v->cols);
		v->cols = (scale_tap *)malloc(sizeof(scale_tap) * (size_t)dw);
		v->cols_cap = v->cols ? dw : 0;
	}
	if (v->rows_cap < dh)
	{
		free(v->rows);
		v->rows = (scale_tap *)malloc(sizeof(scale_tap) * (size_t)dh);
		v->rows_cap = v->rows ? dh : 0;
	}
	if (!v->cols || !v->rows) return;
	make_taps(v->cols, sw, kx, dw);
	make_taps(v->rows, sh, ky, dh);

	for (int y = 0; y < dh; y++)
	{
		const scale_tap r = v->rows[y];
		uint32_t *line = out + (size_t)(y0 + y) * (size_t)stride + (size_t)x0;
		if (y > 0 && r.a == v->rows[y - 1].a && r.b == v->rows[y - 1].b && r.w == v->rows[y - 1].w)
		{
			memcpy(line, line - stride, sizeof(uint32_t) * (size_t)dw);
			continue;
		}
		const uint32_t *above = src + (size_t)r.a * (size_t)sw;
		const uint32_t *below = src + (size_t)r.b * (size_t)sw;
		for (int x = 0; x < dw; x++)
		{
			const scale_tap c = v->cols[x];
			const uint32_t top = blend_pix(above[c.a], above[c.b], c.w);
			line[x] = r.w ? blend_pix(top, blend_pix(below[c.a], below[c.b], c.w), r.w) : top;
		}
	}
}

void view_draw(view *v, const view_style *style, const uint32_t *raw_320x240, const uint32_t *upright_240x320,
	const uint32_t *left, const uint32_t *right, uint32_t *out, int width, int height)
{
	int pw = pic_width(style, height);
	if (pw > width) pw = width;
	const int px = (width - pw) / 2;

	/* Fill background (deep midnight blue matching the SDL2 window) */
	const uint32_t bg = 0xff060912u;
	for (int i = 0; i < width * height; i++)
		out[i] = bg;

	if (style->crt != CRT_OFF)
	{
		crt_render_tate_in(v->crt, raw_320x240, GB_SCREEN_WIDTH, GB_SCREEN_HEIGHT,
			out + px, width, pw, height, style->crt);
	}
	else if (style->smooth)
	{
		scale_rect(v, upright_240x320, UP_W, UP_H, 1, 1, out, width, px, 0, pw, height);
	}
	else
	{
		int k = height / UP_H;
		if (k < 1) k = 1;
		scale_rect(v, upright_240x320, UP_W, UP_H, k, k, out, width, px, 0, pw, height);
	}

	if (style->panels && left && right && px >= 120)
	{
		const int margin = height / 60;
		const int avail_w = px - 2 * margin;
		const int avail_h = height - 2 * margin;
		const double pa = (double)HUD_W / (double)HUD_H;
		int sw, sh;
		if ((double)avail_w / pa <= (double)avail_h)
			sw = avail_w, sh = (int)lround((double)avail_w / pa);
		else
			sh = avail_h, sw = (int)lround((double)avail_h * pa);
		const int sy = (height - sh) / 2;
		const int lx = (px - sw) / 2;
		const int rx = px + pw + (width - (px + pw) - sw) / 2;
		scale_rect(v, left,  HUD_W, HUD_H, 1, 1, out, width, lx, sy, sw, sh);
		scale_rect(v, right, HUD_W, HUD_H, 1, 1, out, width, rx, sy, sw, sh);
	}
}
