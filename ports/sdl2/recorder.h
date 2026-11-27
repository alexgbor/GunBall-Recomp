/*
    Name:        recorder.h
    Description: records Gun Ball frame-for-frame as either an H.264+AAC MP4 (full window view with side panels
                 and CRT) or an uncompressed lossless AVI (240x320 RGB24 + 55,937 Hz stereo PCM)
    Version:     0.2.0
    Created:     27-11-2026

    license:BSD-3-Clause
*/
#ifndef GUNBALL_RECORDER_H
#define GUNBALL_RECORDER_H

#include "view.h"

#include <stddef.h>
#include <stdint.h>

#define RECORDER_SOUND_RATE 48000

/* Opens MP4 (height = 1080 or 1440, view_style) or lossless AVI (if path ends in .avi). Returns 1 on success. */
int recorder_open(const char *path, int height, const view_style *style, char *why, size_t why_size);
void recorder_audio_sample(int16_t left, int16_t right);
int recorder_frame(const uint32_t *raw_320x240, const uint32_t *upright_240x320,
	const uint32_t *left_panel, const uint32_t *right_panel, const view_style *style);
int recorder_close(void);
int recorder_on(void);
int recorder_is_video(void);

#endif
