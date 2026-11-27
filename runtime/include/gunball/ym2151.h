/*
    Name:        ym2151.h
    Description: YM2151 (OPM) 8-channel 4-operator FM sound chip in C11, matching Aaron Giles's ymfm (MAME 0.289)
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
    After Aaron Giles's ymfm (BSD-3-Clause: ymfm_opm.h, ymfm_opm.cpp, ymfm_fm.h, ymfm_fm.ipp, ymfm.h).
*/
#ifndef GUNBALL_YM2151_H
#define GUNBALL_YM2151_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct gb_ym2151_op {
	uint32_t choffs;
	uint32_t opoffs;
	uint32_t phase;             /* 10.10 fixed-point */
	uint16_t env_attenuation;   /* 4.6 fixed-point (0..0x3ff) */
	uint8_t env_state;          /* EG_ATTACK..EG_RELEASE */
	uint8_t key_state;
	uint8_t keyon_live;         /* bit 0 normal, bit 2 CSM */

	/* Cached operator data (ymfm opdata_cache) */
	uint32_t phase_step;        /* 1 == dynamic (PM active) */
	uint32_t total_level;       /* TL << 3 */
	uint32_t block_freq;
	int32_t detune;
	uint32_t multiple;          /* x.1 (0.5 -> 1, 1 -> 2, ...) */
	uint32_t eg_sustain;        /* shifted to 4.6 */
	uint8_t eg_rate[6];
} gb_ym2151_op;

typedef struct gb_ym2151_ch {
	uint32_t choffs;
	int16_t feedback[2];
	int16_t feedback_in;
	uint8_t op_idx[4];
} gb_ym2151_ch;

typedef struct gb_ym2151_intf {
	void *ctx;
	void (*set_timer)(void *ctx, int tnum, int32_t duration_ym_clocks);
	void (*update_irq)(void *ctx, int asserted);
	void (*write_ct)(void *ctx, uint8_t ct_bits);
	void (*set_busy)(void *ctx, uint32_t ym_clocks);
	int (*is_busy)(void *ctx);
} gb_ym2151_intf;

typedef struct gb_ym2151 {
	uint8_t address;
	uint8_t regdata[0x100];

	uint32_t lfo_counter;
	uint32_t noise_lfsr;
	uint8_t noise_counter;
	uint8_t noise_state;
	uint8_t lfo_am;

	uint32_t env_counter;
	uint8_t status;
	uint8_t irq_mask;
	uint8_t irq_state;
	uint8_t timer_running[2];
	uint8_t total_clocks;
	uint32_t active_channels;
	uint32_t modified_channels;
	uint32_t prepare_count;

	gb_ym2151_ch ch[8];
	gb_ym2151_op op[32];

	int16_t lfo_waveform[4][256];

	gb_ym2151_intf intf;
} gb_ym2151;

void gb_ym2151_init(gb_ym2151 *ym, const gb_ym2151_intf *intf);
void gb_ym2151_reset(gb_ym2151 *ym);

uint8_t gb_ym2151_read(gb_ym2151 *ym, uint32_t offset);
uint8_t gb_ym2151_read_status(gb_ym2151 *ym);
void gb_ym2151_write(gb_ym2151 *ym, uint32_t offset, uint8_t data);

void gb_ym2151_timer_expired(gb_ym2151 *ym, int tnum);

/* Generates one stereo sample (out[0] = left, out[1] = right, signed 16-bit after YM3012 FP roundtrip) */
void gb_ym2151_generate(gb_ym2151 *ym, int32_t out[2]);

#ifdef __cplusplus
}
#endif

#endif
