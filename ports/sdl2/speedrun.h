/*
    Name:        speedrun.h
    Description: board-frame speedrun timer for Gun Ball (58 Hz exact, pauses excluded, slowdown included)
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
*/
#ifndef GUNBALL_SPEEDRUN_H
#define GUNBALL_SPEEDRUN_H

#include <stdbool.h>
#include <stdint.h>

enum {
	SPEEDRUN_IDLE,
	SPEEDRUN_RUNNING,
	SPEEDRUN_OVER
};

typedef struct speedrun_view {
	int status;
	uint64_t frames;
} speedrun_view;

void speedrun_clear(void);
void speedrun_vblank(bool playing, uint64_t frame);
speedrun_view speedrun_get(void);
void speedrun_format(char *out, unsigned long size, uint64_t frames);

#endif
