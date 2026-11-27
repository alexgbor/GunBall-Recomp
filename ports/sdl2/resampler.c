/*
    Name:        resampler.c
    Description: band-limited stereo Kaiser-windowed sinc resampler (resampler.h)
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
    After Makaimura Recomp's ports/sdl2/resampler.c (BSD-3-Clause), extended to stereo.
*/
#include "resampler.h"

#include <math.h>
#include <string.h>

#define BETA 8.0
#define PI   3.14159265358979323846
#define HALF (RESAMPLER_TAPS / 2)

static double bessel_i0(double x)
{
	double sum = 1.0, term = 1.0;
	for (int k = 1; k < 40; k++)
	{
		const double f = x / (2.0 * k);
		term *= f * f;
		sum += term;
	}
	return sum;
}

void resampler_init(resampler *r, double input_rate, int output_rate)
{
	const double cutoff = fmin(20000.0, 0.45 * output_rate) / input_rate;
	const double i0_beta = bessel_i0(BETA);
	for (int p = 0; p <= RESAMPLER_PHASES; p++)
	{
		const double fraction = (double)p / RESAMPLER_PHASES;
		double sum = 0.0;
		for (int j = 0; j < RESAMPLER_TAPS; j++)
		{
			const double x = (j - HALF + 1) - fraction;
			const double t = x / HALF;
			const double window = fabs(t) >= 1.0 ? 0.0 : bessel_i0(BETA * sqrt(1.0 - t * t)) / i0_beta;
			const double sinc = x == 0.0 ? 1.0 : sin(2.0 * PI * cutoff * x) / (2.0 * PI * cutoff * x);
			r->kernel[p][j] = (float)(2.0 * cutoff * sinc * window);
			sum += r->kernel[p][j];
		}
		for (int j = 0; j < RESAMPLER_TAPS; j++)
			r->kernel[p][j] = (float)(r->kernel[p][j] / sum);
	}
	memset(r->in_l, 0, sizeof(r->in_l));
	memset(r->in_r, 0, sizeof(r->in_r));
	r->count = HALF - 1;
	r->position = HALF - 1;
}

void resampler_push(resampler *r, float left, float right)
{
	if (r->count < RESAMPLER_INPUT)
	{
		r->in_l[r->count] = left;
		r->in_r[r->count] = right;
		r->count++;
	}
}

static inline int16_t clamp_s16(float v)
{
	return (int16_t)(v > 32767.0f ? 32767 : (v < -32768.0f ? -32768 : lrintf(v)));
}

int resampler_pull(resampler *r, double step, float gain, int16_t *out, int most_frames)
{
	int frames = 0;
	while (frames < most_frames)
	{
		const int at = (int)r->position;
		if (at + HALF >= r->count)
			break;
		const double place = (r->position - at) * RESAMPLER_PHASES;
		const int phase = (int)place;
		const float mix = (float)(place - phase);
		const float *a = r->kernel[phase];
		const float *b = r->kernel[phase + 1];
		const float *inl = r->in_l + at - HALF + 1;
		const float *inr = r->in_r + at - HALF + 1;
		float sum_l = 0.0f, sum_r = 0.0f;
		for (int j = 0; j < RESAMPLER_TAPS; j++)
		{
			const float w = a[j] + (b[j] - a[j]) * mix;
			sum_l += inl[j] * w;
			sum_r += inr[j] * w;
		}
		out[frames * 2 + 0] = clamp_s16(sum_l * gain);
		out[frames * 2 + 1] = clamp_s16(sum_r * gain);
		frames++;
		r->position += step;
	}
	const int drop = (int)r->position - HALF + 1;
	if (drop > 0)
	{
		const int keep = r->count > drop ? r->count - drop : 0;
		memmove(r->in_l, r->in_l + (r->count - keep), (size_t)keep * sizeof(float));
		memmove(r->in_r, r->in_r + (r->count - keep), (size_t)keep * sizeof(float));
		r->count = keep;
		r->position -= drop;
	}
	return frames;
}
