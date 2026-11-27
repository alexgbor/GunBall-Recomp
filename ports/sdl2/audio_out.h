/*
    Name:        audio_out.h
    Description: stereo audio output to SDL2: resamples Gun Ball's 55,937 Hz stereo stream to the host device rate
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
*/
#ifndef GUNBALL_AUDIO_OUT_H
#define GUNBALL_AUDIO_OUT_H

#include <stdint.h>

int audio_out_open(int volume, int latency_ms);
void audio_out_close(void);
void audio_out_sample(int16_t left, int16_t right);
void audio_out_frame(double speed);
void audio_out_pause(int paused);
void audio_out_volume(int volume);
void audio_out_report(void);

#endif
