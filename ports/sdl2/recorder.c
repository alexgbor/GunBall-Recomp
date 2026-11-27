/*
    Name:        recorder.c
    Description: dual MP4 (window view via view.c + encoder.c) and lossless AVI recorder (recorder.h)
    Version:     0.2.0
    Created:     27-11-2026

    license:BSD-3-Clause
*/
#include "recorder.h"

#include "encoder.h"
#include "gunball/sound.h"
#include "gunball/video.h"
#include "resampler.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define UP_W GB_SCREEN_HEIGHT /* 240 */
#define UP_H GB_SCREEN_WIDTH  /* 320 */

/* Shared state */
static int active, mp4_mode;

/* MP4 mode */
static encoder *enc;
static view *vw;
static uint32_t *view_buf;
static int mp4_w, mp4_h;
static resampler mp4_resamp;
static int16_t mp4_pcm[4096 * 2];

/* AVI lossless mode */
static FILE *avi_file;
static uint32_t avi_frames, avi_samples;
static uint8_t *avi_rgb;
static int16_t avi_audio[4096 * 2];
static size_t avi_pending;
typedef struct { uint32_t tag, offset, size; } avi_idx;
static avi_idx *idx_list;
static size_t idx_count, idx_cap;
static long movi_start;

static void put32(FILE *f, uint32_t v)
{
	uint8_t b[4] = { (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24) };
	fwrite(b, 1, 4, f);
}
static void put16(FILE *f, uint16_t v)
{
	uint8_t b[2] = { (uint8_t)v, (uint8_t)(v >> 8) };
	fwrite(b, 1, 2, f);
}
static void put4cc(FILE *f, const char *s) { fwrite(s, 1, 4, f); }

static void record_idx(const char *tag, uint32_t off, uint32_t sz)
{
	if (idx_count == idx_cap)
	{
		idx_cap = idx_cap ? idx_cap * 2 : 1024;
		idx_list = (avi_idx *)realloc(idx_list, idx_cap * sizeof(*idx_list));
	}
	if (idx_list)
	{
		const uint32_t t = (uint32_t)(uint8_t)tag[0] | ((uint32_t)(uint8_t)tag[1] << 8)
			| ((uint32_t)(uint8_t)tag[2] << 16) | ((uint32_t)(uint8_t)tag[3] << 24);
		idx_list[idx_count++] = (avi_idx){ t, off, sz };
	}
}

static void write_avi_headers(FILE *f, uint32_t riff_sz, uint32_t movi_sz)
{
	const uint32_t frame_bytes = (uint32_t)(UP_W * UP_H * 3);
	const uint32_t hdrl_sz = 4 + 64 + 124 + 102;
	fseek(f, 0, SEEK_SET);
	put4cc(f, "RIFF"); put32(f, riff_sz); put4cc(f, "AVI ");
	put4cc(f, "LIST"); put32(f, hdrl_sz); put4cc(f, "hdrl");
	put4cc(f, "avih"); put32(f, 56);
	put32(f, 1000000u / 58u); put32(f, frame_bytes * 58u); put32(f, 0);
	put32(f, 0x10); put32(f, avi_frames); put32(f, 0); put32(f, 2); put32(f, frame_bytes);
	put32(f, UP_W); put32(f, UP_H); put32(f, 0); put32(f, 0); put32(f, 0); put32(f, 0);
	put4cc(f, "LIST"); put32(f, 116); put4cc(f, "strl");
	put4cc(f, "strh"); put32(f, 56);
	put4cc(f, "vids"); put4cc(f, "DIB "); put32(f, 0); put32(f, 0); put32(f, 0);
	put32(f, 1); put32(f, 58); put32(f, 0); put32(f, avi_frames);
	put32(f, frame_bytes); put32(f, 0); put32(f, 0); put16(f, 0); put16(f, 0); put16(f, UP_W); put16(f, UP_H);
	put4cc(f, "strf"); put32(f, 40);
	put32(f, 40); put32(f, UP_W); put32(f, UP_H); put16(f, 1); put16(f, 24);
	put32(f, 0); put32(f, frame_bytes); put32(f, 0); put32(f, 0); put32(f, 0); put32(f, 0);
	put4cc(f, "LIST"); put32(f, 94); put4cc(f, "strl");
	put4cc(f, "strh"); put32(f, 56);
	put4cc(f, "auds"); put32(f, 0); put32(f, 0); put32(f, 0); put32(f, 0);
	put32(f, 1); put32(f, GB_YM_SAMPLE_RATE); put32(f, 0); put32(f, avi_samples);
	put32(f, GB_YM_SAMPLE_RATE * 4u); put32(f, 0); put32(f, 4); put32(f, 0); put32(f, 0);
	put4cc(f, "strf"); put32(f, 18);
	put16(f, 1); put16(f, 2); put32(f, GB_YM_SAMPLE_RATE); put32(f, GB_YM_SAMPLE_RATE * 4u);
	put16(f, 4); put16(f, 16); put16(f, 0);
	put4cc(f, "LIST"); put32(f, movi_sz); put4cc(f, "movi");
}

static int ends_avi(const char *p)
{
	const size_t n = strlen(p);
	return n >= 4 && p[n - 4] == '.' && (p[n - 3] | 0x20) == 'a'
		&& (p[n - 2] | 0x20) == 'v' && (p[n - 1] | 0x20) == 'i';
}

int recorder_open(const char *path, int height, const view_style *style, char *why, size_t why_size)
{
	recorder_close();
	if (ends_avi(path))
	{
		avi_file = fopen(path, "wb");
		if (!avi_file) { if (why && why_size) snprintf(why, why_size, "cannot create AVI"); return 0; }
		avi_rgb = (uint8_t *)malloc((size_t)UP_W * (size_t)UP_H * 3u);
		if (!avi_rgb) { fclose(avi_file); avi_file = NULL; return 0; }
		avi_frames = avi_samples = 0; avi_pending = 0; idx_count = 0;
		write_avi_headers(avi_file, 0, 0);
		movi_start = ftell(avi_file) - 4;
		mp4_mode = 0;
		active = 1;
		return 1;
	}

	mp4_h = height > 0 ? height : 1080;
	mp4_w = view_width(style, mp4_h);
	const unsigned bitrate = mp4_h >= 1440 ? 24000000u : 12000000u;
	vw = view_create();
	view_buf = (uint32_t *)malloc((size_t)mp4_w * (size_t)mp4_h * sizeof(uint32_t));
	enc = (vw && view_buf) ? encoder_open(path, mp4_w, mp4_h, 58, 1, bitrate, RECORDER_SOUND_RATE, why, why_size) : NULL;
	if (!enc)
	{
		view_destroy(vw); vw = NULL;
		free(view_buf); view_buf = NULL;
		return 0;
	}
	resampler_init(&mp4_resamp, (double)GB_YM_SAMPLE_RATE, RECORDER_SOUND_RATE);
	mp4_mode = 1;
	active = 1;
	return 1;
}

static void flush_avi_audio(void)
{
	if (!avi_file || avi_pending == 0) return;
	const uint32_t bytes = (uint32_t)(avi_pending * 4u);
	const uint32_t off = (uint32_t)(ftell(avi_file) - movi_start);
	put4cc(avi_file, "01wb"); put32(avi_file, bytes);
	fwrite(avi_audio, 1, bytes, avi_file);
	record_idx("01wb", off, bytes);
	avi_samples += (uint32_t)avi_pending;
	avi_pending = 0;
}

void recorder_audio_sample(int16_t left, int16_t right)
{
	if (!active) return;
	if (mp4_mode)
	{
		resampler_push(&mp4_resamp, (float)left, (float)right);
	}
	else if (avi_file)
	{
		avi_audio[avi_pending * 2 + 0] = left;
		avi_audio[avi_pending * 2 + 1] = right;
		if (++avi_pending >= 4096)
			flush_avi_audio();
	}
}

int recorder_frame(const uint32_t *raw_320x240, const uint32_t *upright_240x320,
	const uint32_t *left_panel, const uint32_t *right_panel, const view_style *style)
{
	if (!active) return 1;
	if (mp4_mode)
	{
		view_draw(vw, style, raw_320x240, upright_240x320, left_panel, right_panel, view_buf, mp4_w, mp4_h);
		if (!encoder_picture(enc, view_buf))
			return 0;
		const double step = (double)GB_YM_SAMPLE_RATE / (double)RECORDER_SOUND_RATE;
		const int n = resampler_pull(&mp4_resamp, step, 1.0f, mp4_pcm, 4096);
		if (n > 0 && !encoder_sound(enc, mp4_pcm, n))
			return 0;
		return 1;
	}

	flush_avi_audio();
	uint8_t *dst = avi_rgb;
	for (int y = UP_H - 1; y >= 0; y--)
	{
		const uint32_t *row = upright_240x320 + (size_t)y * UP_W;
		for (int x = 0; x < UP_W; x++)
		{
			const uint32_t p = row[x];
			*dst++ = (uint8_t)(p & 0xffu);
			*dst++ = (uint8_t)((p >> 8) & 0xffu);
			*dst++ = (uint8_t)((p >> 16) & 0xffu);
		}
	}
	const uint32_t bytes = (uint32_t)(UP_W * UP_H * 3);
	const uint32_t off = (uint32_t)(ftell(avi_file) - movi_start);
	put4cc(avi_file, "00dc"); put32(avi_file, bytes);
	fwrite(avi_rgb, 1, bytes, avi_file);
	record_idx("00dc", off, bytes);
	avi_frames++;
	return 1;
}

int recorder_close(void)
{
	if (!active) return 1;
	active = 0;
	if (mp4_mode)
	{
		const int ok = encoder_close(enc);
		enc = NULL;
		view_destroy(vw); vw = NULL;
		free(view_buf); view_buf = NULL;
		return ok;
	}
	if (!avi_file) return 1;
	flush_avi_audio();
	const long movi_end = ftell(avi_file);
	const uint32_t movi_sz = (uint32_t)(movi_end - movi_start);
	put4cc(avi_file, "idx1"); put32(avi_file, (uint32_t)(idx_count * 16u));
	for (size_t i = 0; i < idx_count; i++)
	{
		put32(avi_file, idx_list[i].tag);
		put32(avi_file, 0x10);
		put32(avi_file, idx_list[i].offset);
		put32(avi_file, idx_list[i].size);
	}
	const long end = ftell(avi_file);
	write_avi_headers(avi_file, (uint32_t)(end - 8), movi_sz);
	fclose(avi_file); avi_file = NULL;
	free(avi_rgb); avi_rgb = NULL;
	free(idx_list); idx_list = NULL; idx_count = idx_cap = 0;
	return 1;
}

int recorder_on(void) { return active; }
int recorder_is_video(void) { return active && mp4_mode; }
