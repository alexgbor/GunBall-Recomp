/*
    Name:        recorder.c
    Description: uncompressed RIFF AVI recorder (RGB24 bottom-up video + 16-bit stereo PCM audio) (recorder.h)
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
*/
#include "recorder.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static FILE *avi_file;
static int rec_w, rec_h, rec_fps, rec_rate;
static uint32_t video_frames, audio_samples;
static uint8_t *rgb_buf;
static int16_t audio_buf[4096 * 2];
static size_t audio_pending;

typedef struct { uint32_t tag, offset, size; } idx_entry;
static idx_entry *idx;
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
		idx = (idx_entry *)realloc(idx, idx_cap * sizeof(*idx));
	}
	if (idx)
	{
		uint32_t t = (uint32_t)(uint8_t)tag[0] | ((uint32_t)(uint8_t)tag[1] << 8)
			| ((uint32_t)(uint8_t)tag[2] << 16) | ((uint32_t)(uint8_t)tag[3] << 24);
		idx[idx_count++] = (idx_entry){ t, off, sz };
	}
}

static void write_headers(FILE *f, uint32_t riff_sz, uint32_t movi_sz)
{
	const uint32_t frame_bytes = (uint32_t)(rec_w * rec_h * 3);
	const uint32_t hdrl_sz = 4 + 64 + 124 + 102;
	fseek(f, 0, SEEK_SET);
	put4cc(f, "RIFF"); put32(f, riff_sz); put4cc(f, "AVI ");
	put4cc(f, "LIST"); put32(f, hdrl_sz); put4cc(f, "hdrl");
	/* avih (56 bytes payload -> 64 total) */
	put4cc(f, "avih"); put32(f, 56);
	put32(f, (uint32_t)(1000000 / rec_fps)); put32(f, frame_bytes * (uint32_t)rec_fps); put32(f, 0);
	put32(f, 0x10); /* AVIF_HASINDEX */
	put32(f, video_frames); put32(f, 0); put32(f, 2); put32(f, frame_bytes);
	put32(f, (uint32_t)rec_w); put32(f, (uint32_t)rec_h);
	put32(f, 0); put32(f, 0); put32(f, 0); put32(f, 0);
	/* strl video: 4 + 64 (strh) + 48 (strf) = 116 -> LIST 124 */
	put4cc(f, "LIST"); put32(f, 116); put4cc(f, "strl");
	put4cc(f, "strh"); put32(f, 56);
	put4cc(f, "vids"); put4cc(f, "DIB "); put32(f, 0); put32(f, 0); put32(f, 0);
	put32(f, 1); put32(f, (uint32_t)rec_fps); put32(f, 0); put32(f, video_frames);
	put32(f, frame_bytes); put32(f, 0); put32(f, 0); put16(f, 0); put16(f, 0);
	put16(f, (uint16_t)rec_w); put16(f, (uint16_t)rec_h);
	put4cc(f, "strf"); put32(f, 40);
	put32(f, 40); put32(f, (uint32_t)rec_w); put32(f, (uint32_t)rec_h);
	put16(f, 1); put16(f, 24); put32(f, 0); put32(f, frame_bytes);
	put32(f, 0); put32(f, 0); put32(f, 0); put32(f, 0);
	/* strl audio: 4 + 64 (strh) + 26 (strf) = 94 -> LIST 102 */
	put4cc(f, "LIST"); put32(f, 94); put4cc(f, "strl");
	put4cc(f, "strh"); put32(f, 56);
	put4cc(f, "auds"); put32(f, 0); put32(f, 0); put32(f, 0); put32(f, 0);
	put32(f, 1); put32(f, (uint32_t)rec_rate); put32(f, 0); put32(f, audio_samples);
	put32(f, (uint32_t)rec_rate * 4u); put32(f, 0); put32(f, 4); put32(f, 0); put32(f, 0);
	put4cc(f, "strf"); put32(f, 18);
	put16(f, 1); put16(f, 2); put32(f, (uint32_t)rec_rate); put32(f, (uint32_t)rec_rate * 4u);
	put16(f, 4); put16(f, 16); put16(f, 0);
	/* movi LIST */
	put4cc(f, "LIST"); put32(f, movi_sz); put4cc(f, "movi");
}

int recorder_start(const char *path, int width, int height, int fps, int audio_rate)
{
	recorder_stop();
	avi_file = fopen(path, "wb");
	if (!avi_file) return 0;
	rec_w = width; rec_h = height; rec_fps = fps; rec_rate = audio_rate;
	video_frames = 0; audio_samples = 0; audio_pending = 0; idx_count = 0;
	rgb_buf = (uint8_t *)malloc((size_t)width * (size_t)height * 3u);
	if (!rgb_buf) { fclose(avi_file); avi_file = NULL; return 0; }
	write_headers(avi_file, 0, 0);
	movi_start = ftell(avi_file) - 4;
	return 1;
}

static void flush_audio(void)
{
	if (!avi_file || audio_pending == 0) return;
	const uint32_t bytes = (uint32_t)(audio_pending * 4u);
	const uint32_t off = (uint32_t)(ftell(avi_file) - movi_start);
	put4cc(avi_file, "01wb");
	put32(avi_file, bytes);
	fwrite(audio_buf, 1, bytes, avi_file);
	record_idx("01wb", off, bytes);
	audio_samples += (uint32_t)audio_pending;
	audio_pending = 0;
}

void recorder_audio_sample(int16_t left, int16_t right)
{
	if (!avi_file) return;
	audio_buf[audio_pending * 2 + 0] = left;
	audio_buf[audio_pending * 2 + 1] = right;
	if (++audio_pending >= 4096)
		flush_audio();
}

void recorder_video_frame(const uint32_t *argb)
{
	if (!avi_file || !rgb_buf) return;
	flush_audio();
	/* Bottom-up BGR24 for standard AVI DIB */
	uint8_t *dst = rgb_buf;
	for (int y = rec_h - 1; y >= 0; y--)
	{
		const uint32_t *row = argb + (size_t)y * (size_t)rec_w;
		for (int x = 0; x < rec_w; x++)
		{
			const uint32_t p = row[x];
			*dst++ = (uint8_t)(p & 0xffu);
			*dst++ = (uint8_t)((p >> 8) & 0xffu);
			*dst++ = (uint8_t)((p >> 16) & 0xffu);
		}
	}
	const uint32_t bytes = (uint32_t)(rec_w * rec_h * 3);
	const uint32_t off = (uint32_t)(ftell(avi_file) - movi_start);
	put4cc(avi_file, "00dc");
	put32(avi_file, bytes);
	fwrite(rgb_buf, 1, bytes, avi_file);
	record_idx("00dc", off, bytes);
	video_frames++;
}

void recorder_stop(void)
{
	if (!avi_file) return;
	flush_audio();
	const long movi_end = ftell(avi_file);
	const uint32_t movi_sz = (uint32_t)(movi_end - movi_start);
	put4cc(avi_file, "idx1");
	put32(avi_file, (uint32_t)(idx_count * 16u));
	for (size_t i = 0; i < idx_count; i++)
	{
		put32(avi_file, idx[i].tag);
		put32(avi_file, 0x10); /* AVIIF_KEYFRAME */
		put32(avi_file, idx[i].offset);
		put32(avi_file, idx[i].size);
	}
	const long total_end = ftell(avi_file);
	write_headers(avi_file, (uint32_t)(total_end - 8), movi_sz);
	fclose(avi_file);
	avi_file = NULL;
	free(rgb_buf); rgb_buf = NULL;
	free(idx); idx = NULL; idx_count = idx_cap = 0;
}

int recorder_on(void) { return avi_file != NULL; }
