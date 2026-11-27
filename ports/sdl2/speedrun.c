/*
    Name:        speedrun.c
    Description: board-frame speedrun timer for Gun Ball (speedrun.h)
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
*/
#include "speedrun.h"

#include <stdio.h>

static int state = SPEEDRUN_IDLE;
static uint64_t start_frame;
static uint64_t elapsed_frames;
static bool was_playing;

void speedrun_clear(void)
{
	state = SPEEDRUN_IDLE;
	start_frame = 0;
	elapsed_frames = 0;
	was_playing = false;
}

void speedrun_vblank(bool playing, uint64_t frame)
{
	if (playing && !was_playing)
	{
		state = SPEEDRUN_RUNNING;
		start_frame = frame;
		elapsed_frames = 0;
	}
	else if (playing && state == SPEEDRUN_RUNNING)
	{
		elapsed_frames = frame - start_frame;
	}
	else if (!playing && was_playing && state == SPEEDRUN_RUNNING)
	{
		state = SPEEDRUN_OVER;
	}
	was_playing = playing;
}

speedrun_view speedrun_get(void)
{
	return (speedrun_view){ state, elapsed_frames };
}

void speedrun_format(char *out, unsigned long size, uint64_t frames)
{
	/* Gun Ball runs at 58.0 Hz exact in MAME */
	const uint64_t centis = (frames * 100ull + 29ull) / 58ull;
	const uint64_t cs = centis % 100ull;
	const uint64_t total_sec = centis / 100ull;
	const uint64_t sec = total_sec % 60ull;
	const uint64_t min = (total_sec / 60ull) % 60ull;
	const uint64_t hr = total_sec / 3600ull;
	if (hr > 0)
		snprintf(out, size, "%llu:%02llu:%02llu.%02llu",
			(unsigned long long)hr, (unsigned long long)min, (unsigned long long)sec, (unsigned long long)cs);
	else
		snprintf(out, size, "%llu:%02llu.%02llu",
			(unsigned long long)min, (unsigned long long)sec, (unsigned long long)cs);
}
