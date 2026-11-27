/*
    Name:        replays.h
    Description: manages saved frame-accurate input replays (replays/*.inp) newest first
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
*/
#ifndef GUNBALL_REPLAYS_H
#define GUNBALL_REPLAYS_H

#define REPLAY_NAME 64

int replays_list(const char *folder, char names[][REPLAY_NAME], int max);
void replays_delete(const char *folder, const char *name);
void replays_describe(const char *name, char *label, int label_size, char *value, int value_size);

#endif
