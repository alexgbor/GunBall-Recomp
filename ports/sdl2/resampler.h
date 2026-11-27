/*
    Name:        resampler.h
    Description: band-limited stereo Kaiser-windowed sinc resampler (55,937 Hz -> host audio device rate)
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
    After Makaimura Recomp's ports/sdl2/resampler.h (BSD-3-Clause), extended to interleaved stereo.
*/
#ifndef GUNBALL_RESAMPLER_H
#define GUNBALL_RESAMPLER_H

#include <stdint.h>

#define RESAMPLER_TAPS   64
#define RESAMPLER_PHASES 256
#define RESAMPLER_INPUT  16384

typedef struct resampler {
	float kernel[RESAMPLER_PHASES + 1][RESAMPLER_TAPS];
	float in_l[RESAMPLER_INPUT];
	float in_r[RESAMPLER_INPUT];
	int count;
	double position;
} resampler;

void resampler_init(resampler *r, double input_rate, int output_rate);
void resampler_push(resampler *r, float left, float right);
/* Writes up to 'most_frames' interleaved stereo int16 frames (2 * most_frames int16 values). Returns frames written. */
int resampler_pull(resampler *r, double step, float gain, int16_t *out, int most_frames);

#endif
