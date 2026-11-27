/*
    Name:        recorder.h
    Description: uncompressed lossless AVI recorder (240x320 RGB24 at 58 Hz + 55,937 Hz 16-bit stereo PCM)
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
*/
#ifndef GUNBALL_RECORDER_H
#define GUNBALL_RECORDER_H

#include <stdint.h>

int recorder_start(const char *path, int width, int height, int fps, int audio_rate);
void recorder_video_frame(const uint32_t *argb_pixels);
void recorder_audio_sample(int16_t left, int16_t right);
void recorder_stop(void);
int recorder_on(void);

#endif
