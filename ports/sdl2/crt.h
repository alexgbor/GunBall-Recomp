/*
    Name:        crt.h
    Description: arcade CRT look (linear-light Gaussian beam, blooming scanlines, slot mask / aperture grille)
                 with native TATE (ROT270) vertical cabinet orientation
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
    After Makaimura Recomp's ports/sdl2/crt.h (BSD-3-Clause).
*/
#ifndef GUNBALL_CRT_H
#define GUNBALL_CRT_H

#include <stdint.h>

enum {
	CRT_OFF,
	CRT_SCANLINES,
	CRT_ARCADE,
	CRT_PVM,
	CRT_STYLES
};

typedef struct crt_context crt_context;

crt_context *crt_create(void);
void crt_destroy(crt_context *c);

/* Renders the unrotated 320x240 source with CRT scanlines along the tube's real horizontal axis and rotates
   270 deg CCW into the upright vertical destination (dw x dh, stride pixels/row) so scanlines run vertically
   as on a real vertical (TATE) arcade cabinet. */
void crt_render_tate(const uint32_t *source, int sw, int sh, uint32_t *out, int dw, int dh, int style);
void crt_render_tate_in(crt_context *c, const uint32_t *source, int sw, int sh, uint32_t *out, int stride,
	int dw, int dh, int style);

#endif
