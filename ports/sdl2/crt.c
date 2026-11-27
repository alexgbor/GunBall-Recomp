/*
    Name:        crt.c
    Description: arcade CRT renderer in linear light with TATE (ROT270) vertical scanlines (crt.h)
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
    After Makaimura Recomp's ports/sdl2/crt.c (BSD-3-Clause), rotated 270 deg CCW at output write so the
    tube's 240 scanlines run vertically as on Gun Ball's vertical cabinet monitor.
*/
#include "crt.h"

#include <SDL.h>

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define LEVELS    1024
#define DISTANCES 64
#define TONES     8192
#define TAPS      5

typedef struct {
	float spot;
	float thin, wide;
	float mask;
	float vignette;
} crt_look;

static const crt_look looks[CRT_STYLES] = {
	{ 0 },
	{ 0.34f, 0.18f, 0.34f, 1.00f, 0.06f },
	{ 0.38f, 0.20f, 0.36f, 0.62f, 0.08f },
	{ 0.30f, 0.16f, 0.31f, 0.58f, 0.05f },
};

static float to_linear[256];
static uint8_t tone[TONES];
static float beam[CRT_STYLES][DISTANCES + 1][LEVELS];
static int tables_ready;
static const float zero_beam[LEVELS];
static SDL_SpinLock tables_lock;

static void make_tables(void)
{
	for (int i = 0; i < 256; i++)
		to_linear[i] = powf((float)i / 255.0f, 2.4f);
	for (int i = 0; i < TONES; i++)
	{
		float light = 2.0f * (float)i / (TONES - 1);
		if (light > 0.85f)
			light = 0.85f + 0.15f * (1.0f - expf(-(light - 0.85f) / 0.15f));
		tone[i] = (uint8_t)lrintf(255.0f * powf(light, 1.0f / 2.2f));
	}
	for (int s = 1; s < CRT_STYLES; s++)
		for (int d = 0; d <= DISTANCES; d++)
			for (int l = 0; l < LEVELS; l++)
			{
				const float level = (float)l / (LEVELS - 1);
				const float distance = (float)d / DISTANCES;
				const float sigma = looks[s].thin + (looks[s].wide - looks[s].thin) * sqrtf(level);
				beam[s][d][l] = level * expf(-0.5f * distance * distance / (sigma * sigma));
			}
	tables_ready = 1;
}

struct crt_context {
	uint16_t *lines;
	float *factors;
	int factors_style, factors_tw;
	int lines_width, lines_height;
	int *taps_start;
	float *taps_weight;
	int taps_style, taps_sw, taps_tw;
};

static crt_context shared;

crt_context *crt_create(void)
{
	return (crt_context *)calloc(1, sizeof(crt_context));
}

void crt_destroy(crt_context *c)
{
	if (!c)
		return;
	free(c->lines);
	free(c->factors);
	free(c->taps_start);
	free(c->taps_weight);
	free(c);
}

static void build_taps(crt_context *c, int style, int sw, int tw)
{
	if (c->taps_start && c->taps_style == style && c->taps_sw == sw && c->taps_tw == tw)
		return;
	free(c->taps_start);
	free(c->taps_weight);
	c->taps_start = (int *)malloc(sizeof(int) * (size_t)tw);
	c->taps_weight = (float *)malloc(sizeof(float) * (size_t)tw * TAPS);
	const float sigma = looks[style].spot;
	for (int x = 0; x < tw; x++)
	{
		const float u = (x + 0.5f) * (float)sw / (float)tw - 0.5f;
		const int first = (int)floorf(u) - TAPS / 2 + 1;
		float total = 0.0f;
		for (int k = 0; k < TAPS; k++)
		{
			const float d = (first + k) - u;
			const float w = expf(-0.5f * d * d / (sigma * sigma));
			c->taps_weight[x * TAPS + k] = w;
			total += w;
		}
		for (int k = 0; k < TAPS; k++)
			c->taps_weight[x * TAPS + k] /= total;
		c->taps_start[x] = first;
	}
	c->taps_style = style;
	c->taps_sw = sw;
	c->taps_tw = tw;
}

static inline float mask_at(int style, int x, int y, int c, float dark)
{
	if (style == CRT_PVM)
		return (x % 3 == c) ? 1.0f : dark;
	if (style == CRT_ARCADE)
	{
		const int triad = x / 3, row = (y + (triad & 1) * 2) % 4;
		return ((x % 3 == c) ? 1.0f : dark) * (row == 3 ? 0.75f : 1.0f);
	}
	return 1.0f;
}

typedef struct {
	crt_context *c;
	const uint32_t *source;
	uint32_t *out;
	int stride;
	int sw, sh;
	int tw, th;  /* tube-space dimensions: tw = dh (along 320), th = dw (along 240 scanlines) */
	int style;
	float gain;
} crt_frame;

typedef struct {
	const crt_frame *f;
	void (*fn)(const crt_frame *, int, int);
	int first, end;
} crt_share;

static int run_share(void *data)
{
	crt_share *s = (crt_share *)data;
	s->fn(s->f, s->first, s->end);
	return 0;
}

static void run_parallel(const crt_frame *f, void (*fn)(const crt_frame *, int, int), int count)
{
	enum { MOST = 16 };
	int threads = SDL_GetCPUCount();
	if (threads < 1) threads = 1;
	if (threads > 8) threads = 8;
	if (count < threads * 4) threads = 1;
	crt_share shares[MOST];
	SDL_Thread *started[MOST] = { 0 };
	for (int t = 0; t < threads; t++)
	{
		shares[t] = (crt_share){ f, fn, count * t / threads, count * (t + 1) / threads };
		if (t < threads - 1)
			started[t] = SDL_CreateThread(run_share, "crt", &shares[t]);
		if (!started[t])
			run_share(&shares[t]);
	}
	for (int t = 0; t < threads - 1; t++)
		if (started[t])
			SDL_WaitThread(started[t], NULL);
}

static void pass_horizontal(const crt_frame *fr, int first, int end)
{
	const int sw = fr->sw, tw = fr->tw;
	const int *taps_start = fr->c->taps_start;
	const float *taps_weight = fr->c->taps_weight;
	uint16_t *lines = fr->c->lines;

	for (int y = first; y < end; y++)
	{
		const uint32_t *row = fr->source + (size_t)y * (size_t)sw;
		uint16_t *outline = lines + (size_t)y * (size_t)tw * 3u;
		for (int x = 0; x < tw; x++)
		{
			float r = 0.0f, g = 0.0f, b = 0.0f;
			const int start = taps_start[x];
			for (int k = 0; k < TAPS; k++)
			{
				int sx = start + k;
				if (sx < 0) sx = 0;
				else if (sx >= sw) sx = sw - 1;
				const uint32_t p = row[sx];
				const float w = taps_weight[x * TAPS + k];
				r += w * to_linear[(p >> 16) & 255];
				g += w * to_linear[(p >> 8) & 255];
				b += w * to_linear[p & 255];
			}
			outline[3 * x + 0] = (uint16_t)(r * (LEVELS - 1) + 0.5f);
			outline[3 * x + 1] = (uint16_t)(g * (LEVELS - 1) + 0.5f);
			outline[3 * x + 2] = (uint16_t)(b * (LEVELS - 1) + 0.5f);
		}
	}
}

/* Each tube scanline oy in [0..th) maps to upright output column ox = oy; tube x in [0..tw) maps to row (tw-1-x). */
static void pass_vertical_rot270(const crt_frame *fr, int first, int end)
{
	const int sh = fr->sh, tw = fr->tw, th = fr->th, style = fr->style, stride = fr->stride;
	const crt_look *l = &looks[style];
	const uint16_t *lines = fr->c->lines;
	const float *factors = fr->c->factors;

	for (int oy = first; oy < end; oy++)
	{
		const float v = (oy + 0.5f) * (float)sh / (float)th - 0.5f;
		const int above = (int)floorf(v);
		const float f = v - above;
		const int da = (int)lrintf(f * DISTANCES);
		const int db = DISTANCES - da;
		const uint16_t *la = lines + (size_t)(above < 0 ? 0 : above) * (size_t)tw * 3u;
		const uint16_t *lb = lines + (size_t)(above + 1 >= sh ? sh - 1 : above + 1) * (size_t)tw * 3u;
		const float *ba = above < 0 ? zero_beam : beam[style][da];
		const float *bb = above + 1 >= sh ? zero_beam : beam[style][db];
		const float ny = 2.0f * (float)oy / (float)th - 1.0f;
		const float row_shade = (1.0f - 0.5f * l->vignette * ny * ny) * (TONES - 1) / 2.0f;
		const float *factor = factors + (size_t)(oy & 3) * (size_t)tw * 3u;

		for (int x = 0; x < tw; x++)
		{
			uint32_t pixel = 0xff000000u;
			for (int c = 0; c < 3; c++)
			{
				const int i = 3 * x + c;
				const float light = (ba[la[i]] + bb[lb[i]]) * factor[i] * row_shade;
				const int idx = (int)light;
				const uint8_t ch = tone[idx < TONES ? idx : TONES - 1];
				pixel |= (uint32_t)ch << (16 - 8 * c);
			}
			/* ROT270 CCW: tube (x, oy) -> upright (col = oy, row = tw - 1 - x) */
			fr->out[(size_t)(tw - 1 - x) * (size_t)stride + (size_t)oy] = pixel;
		}
	}
}

void crt_render_tate_in(crt_context *c, const uint32_t *source, int sw, int sh, uint32_t *out, int stride,
	int dw, int dh, int style)
{
	if (style <= CRT_OFF || style >= CRT_STYLES || dw <= 0 || dh <= 0)
		return;
	SDL_AtomicLock(&tables_lock);
	if (!tables_ready)
		make_tables();
	SDL_AtomicUnlock(&tables_lock);

	/* Tube horizontal axis maps to upright vertical axis (dh); tube vertical axis maps to upright width (dw) */
	const int tw = dh;
	const int th = dw;
	build_taps(c, style, sw, tw);
	if (!c->lines || c->lines_width != tw || c->lines_height != sh)
	{
		free(c->lines);
		c->lines = (uint16_t *)malloc(sizeof(uint16_t) * 3u * (size_t)tw * (size_t)sh);
		c->lines_width = tw;
		c->lines_height = sh;
	}
	const crt_look *l = &looks[style];
	crt_frame fr = { c, source, out, stride, sw, sh, tw, th, style, 1.0f };
	run_parallel(&fr, pass_horizontal, sh);

	const float mask_mean = style == CRT_ARCADE ? (1.0f + 2.0f * l->mask) / 3.0f * (3.0f + 0.75f) / 4.0f
		: style == CRT_PVM ? (1.0f + 2.0f * l->mask) / 3.0f : 1.0f;
	fr.gain = 1.30f * (1.0f + 0.7f * (1.0f / mask_mean - 1.0f));
	if (!c->factors || c->factors_style != style || c->factors_tw != tw)
	{
		free(c->factors);
		c->factors = (float *)malloc(sizeof(float) * 4u * 3u * (size_t)tw);
		for (int r = 0; r < 4; r++)
			for (int x = 0; x < tw; x++)
			{
				const float nx = 2.0f * (float)x / (float)tw - 1.0f;
				for (int k = 0; k < 3; k++)
					c->factors[((size_t)r * (size_t)tw + (size_t)x) * 3u + (size_t)k] =
						fr.gain * mask_at(style, x, r, k, l->mask) * (1.0f - 0.5f * l->vignette * nx * nx);
			}
		c->factors_style = style;
		c->factors_tw = tw;
	}
	run_parallel(&fr, pass_vertical_rot270, th);
}

void crt_render_tate(const uint32_t *source, int sw, int sh, uint32_t *out, int dw, int dh, int style)
{
	crt_render_tate_in(&shared, source, sw, sh, out, dw, dw, dh, style);
}
