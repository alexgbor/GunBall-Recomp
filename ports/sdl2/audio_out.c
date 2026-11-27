/*
    Name:        audio_out.c
    Description: stereo SDL2 audio queue with dynamic rate nudging (audio_out.h)
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
    After Makaimura Recomp's ports/sdl2/audio_out.c (BSD-3-Clause), adapted for Gun Ball's 55,937 Hz stereo stream.
*/
#include "audio_out.h"
#include "resampler.h"

#include "gunball/sound.h"

#include <SDL.h>
#include <stdio.h>

static SDL_AudioDeviceID device;
static int rate;
static float gain;
static int target_frames;
static double error_average;
static resampler converter;
static int16_t output[8192 * 2];

static long frames, dry_frames, low_frames;
static double queued_sum;
static int queued_low = -1, queued_high;

int audio_out_open(int volume, int latency_ms)
{
	SDL_AudioSpec want, have;
	SDL_zero(want);
	want.freq = 48000;
	want.format = AUDIO_S16SYS;
	want.channels = 2;
	want.samples = 512;
	device = SDL_OpenAudioDevice(NULL, 0, &want, &have, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE);
	if (!device)
		return 0;
	rate = have.freq;
	target_frames = rate * latency_ms / 1000;
	audio_out_volume(volume);
	resampler_init(&converter, (double)GB_YM_SAMPLE_RATE, rate);
	error_average = 0.0;
	SDL_PauseAudioDevice(device, 0);
	return 1;
}

void audio_out_close(void)
{
	if (device)
		SDL_CloseAudioDevice(device);
	device = 0;
}

void audio_out_volume(int volume)
{
	gain = (float)(volume / 100.0);
}

void audio_out_sample(int16_t left, int16_t right)
{
	if (device)
		resampler_push(&converter, (float)left, (float)right);
}

void audio_out_pause(int paused)
{
	if (device)
		SDL_PauseAudioDevice(device, paused);
}

void audio_out_frame(double speed)
{
	if (!device)
		return;
	int queued = (int)(SDL_GetQueuedAudioSize(device) / (2 * sizeof(int16_t)));
	if (queued > 4 * target_frames)
	{
		SDL_ClearQueuedAudio(device);
		queued = 0;
	}
	if (queued == 0)
	{
		static const int16_t silence[4096 * 2];
		const int frame = (int)(rate / 58.0);
		int pad = target_frames - frame > 0 ? target_frames - frame : 0;
		while (pad > 0)
		{
			const int n = pad < 4096 ? pad : 4096;
			SDL_QueueAudio(device, silence, (Uint32)(n * 2 * sizeof(int16_t)));
			pad -= n;
		}
		queued = target_frames - frame > 0 ? target_frames - frame : 0;
	}
	if (++frames > 120)
	{
		dry_frames += (queued == 0);
		low_frames += (queued < rate / 100);
		queued_sum += queued;
		if (queued_low < 0 || queued < queued_low) queued_low = queued;
		if (queued > queued_high) queued_high = queued;
	}
	double error = (double)(queued - target_frames) / (double)target_frames;
	if (error > 1.0) error = 1.0;
	if (error < -1.0) error = -1.0;
	error_average += (error - error_average) * 0.05;
	const double step = (double)GB_YM_SAMPLE_RATE * speed / (double)rate * (1.0 + 0.005 * error_average);
	const int count = resampler_pull(&converter, step, gain, output, 8192);
	if (count > 0)
		SDL_QueueAudio(device, output, (Uint32)(count * 2 * sizeof(int16_t)));
}

void audio_out_report(void)
{
	if (device && frames > 120)
	{
		printf("sound: %d Hz stereo, queued %.1f-%.1f ms, %.1f avg (target %.1f); low %ld, dry %ld / %ld frames\n",
			rate, queued_low * 1000.0 / rate, queued_high * 1000.0 / rate,
			queued_sum / (frames - 120) * 1000.0 / rate, target_frames * 1000.0 / rate,
			low_frames, dry_frames, frames - 120);
	}
}
