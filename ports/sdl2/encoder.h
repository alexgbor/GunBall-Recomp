/*
    Name:        encoder.h
    Description: H.264 + AAC stereo MP4 video encoder (Windows Media Foundation Sink Writer, ffmpeg fallback)
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
    After Makaimura Recomp's ports/sdl2/encoder.h (BSD-3-Clause), extended to stereo 16-bit PCM -> AAC.
*/
#ifndef GUNBALL_ENCODER_H
#define GUNBALL_ENCODER_H

#include <stddef.h>
#include <stdint.h>

typedef struct encoder encoder;

encoder *encoder_open(const char *path, int width, int height, unsigned num, unsigned den, unsigned bitrate,
	unsigned sample_rate, char *why, size_t why_size);
int encoder_picture(encoder *e, const uint32_t *pixels);
/* 'frames' stereo sample pairs (2 * frames int16 values) */
int encoder_sound(encoder *e, const int16_t *stereo_pcm, int frames);
int encoder_close(encoder *e);
const char *encoder_name(const encoder *e);

#endif
