/*
    Name:        view.h
    Description: CPU compositor for MP4 video recordings: renders Gun Ball's vertical 240x320 picture (sharp,
                 smooth, or TATE CRT) centered with optional 16:9 side HUD panels
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
    After Makaimura Recomp's ports/sdl2/view.h (BSD-3-Clause), adapted to Gun Ball's vertical 3:4 layout.
*/
#ifndef GUNBALL_VIEW_H
#define GUNBALL_VIEW_H

#include <stdint.h>

typedef struct view_style {
	int monitor_aspect;   /* 1 = 3:4 vertical monitor, 0 = square 240x320 pixels */
	int smooth;
	int crt;              /* crt.h CRT_* */
	int panels;           /* 1 = 16:9 with side panels, 0 = picture width only */
} view_style;

typedef struct view view;

view *view_create(void);
void view_destroy(view *v);

/* Even output width for 'height' lines in 'style' */
int view_width(const view_style *style, int height);

/* Renders raw 320x240 (for TATE CRT) or upright 240x320 picture plus optional HUD_W x HUD_H panels into out (ARGB32) */
void view_draw(view *v, const view_style *style, const uint32_t *raw_320x240, const uint32_t *upright_240x320,
	const uint32_t *left, const uint32_t *right, uint32_t *out, int width, int height);

#endif
