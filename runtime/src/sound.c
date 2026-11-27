/*
    Name:        sound.c
    Description: Gun Ball's sound board: HuC6280 bus (sound_map), DECO 146 soundlatch (IRQ1), YM2151 (IRQ2 + CT
                 port OKI banking + timers A/B), two OKI M6295s, and MAME-matched stereo audio synthesis
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
    After MAME 0.289's src/mame/dataeast/rohga.cpp (BSD-3-Clause, Bryan McPhail): sound_map, sound_bankswitch_w,
    rohga_base (H6280 at 32.22MHz/4/3, YM2151 at 32.22MHz/9 routed 0.36 L/R, OKI1 at 32.22MHz/32 pin7 high routed
    0.46 L+R, OKI2 at 32.22MHz/16 pin7 high routed 0.18 L+R).
*/
#include "gunball/sound.h"

#include <math.h>
#include <string.h>

/* --- Sample generation up to HuC6280 clock 'target' ---------------------------------------------------------- */

static void advance_samples(gb_sound *s, uint64_t target)
{
	static const uint64_t OKI_RATES[2] = { GB_OKI1_SAMPLE_RATE, GB_OKI2_SAMPLE_RATE };

	/* MAME's ymfm_device_base allocates its sound_stream at integer sample_rate(3580000) = 55937 Hz
	   (ymfm_mame.h line 196), so m_total_clocks ticks at 55937 Hz rather than 55937.5 Hz. Each OKI M6295
	   likewise owns its own stream at 7627 Hz / 15255 Hz (ceil(target * rate / GB_H6280_CLOCK) samples). */
	while (s->samples * (uint64_t)GB_H6280_CLOCK < target * (uint64_t)GB_YM_SAMPLE_RATE)
	{
		double oki_val[2];
		for (int i = 0; i < 2; i++)
		{
			while (s->oki_samples[i] * (uint64_t)GB_YM_SAMPLE_RATE <= s->samples * OKI_RATES[i])
			{
				s->oki_prev[i] = s->oki_cur[i];
				s->oki_cur[i] = gb_oki6295_generate(&s->oki[i]);
				s->oki_samples[i]++;
			}
			const uint64_t rem = s->samples * OKI_RATES[i] - (s->oki_samples[i] - 1u) * (uint64_t)GB_YM_SAMPLE_RATE;
			const double frac = (double)rem / (double)GB_YM_SAMPLE_RATE;
			oki_val[i] = s->oki_prev[i] + frac * (s->oki_cur[i] - s->oki_prev[i]);
		}

		int32_t ym_out[2];
		gb_ym2151_generate(&s->ym, ym_out);
		s->samples++;

		if (s->on_sample)
		{
			/* rohga.cpp lines 1411-1420: YM2151 0.36 L/R, OKI1 0.46 L+R, OKI2 0.18 L+R */
			const double oki_mix = 0.46 * oki_val[0] + 0.18 * oki_val[1];
			const double dl = (0.36 * ((double)ym_out[0] / 32768.0) + oki_mix) * 32768.0;
			const double dr = (0.36 * ((double)ym_out[1] / 32768.0) + oki_mix) * 32768.0;
			const long il = lround(dl);
			const long ir = lround(dr);
			const int16_t sl = (int16_t)(il < -32768 ? -32768 : (il > 32767 ? 32767 : il));
			const int16_t sr = (int16_t)(ir < -32768 ? -32768 : (ir > 32767 ? 32767 : ir));
			s->on_sample(s->hook_ctx, sl, sr);
		}
	}

	/* Bring each OKI stream all the way to 'target' so status reads and writes match MAME's stream->update() */
	for (int i = 0; i < 2; i++)
	{
		while (s->oki_samples[i] * (uint64_t)GB_H6280_CLOCK < target * OKI_RATES[i])
		{
			s->oki_prev[i] = s->oki_cur[i];
			s->oki_cur[i] = gb_oki6295_generate(&s->oki[i]);
			s->oki_samples[i]++;
		}
	}
}

/* --- YM2151 callbacks ---------------------------------------------------------------------------------------- */

static void ym_set_timer(void *ctx, int tnum, int32_t duration_ym_clocks)
{
	gb_sound *s = (gb_sound *)ctx;
	if (duration_ym_clocks < 0)
	{
		s->ym_timer_at[tnum] = UINT64_MAX;
		return;
	}
	/* YM2151/H6280 clock ratio is 4/3 exact; duration_ym_clocks is a multiple of 64 */
	const uint64_t delta_h = ((uint64_t)(uint32_t)duration_ym_clocks * 3ull) / 4ull;
	s->ym_timer_at[tnum] = gb_h6280_now(&s->cpu) + delta_h;
	/* Shorten an active CPU slice so the timer fires on time */
	if (s->cpu.icount > 0 && delta_h < (uint64_t)s->cpu.icount)
		s->cpu.icount = (int)delta_h;
}

static void ym_update_irq(void *ctx, int asserted)
{
	gb_sound *s = (gb_sound *)ctx;
	gb_h6280_set_irq(&s->cpu, GB_H6280_IRQ2, asserted);
}

static void ym_write_ct(void *ctx, uint8_t ct_bits)
{
	gb_sound *s = (gb_sound *)ctx;
	advance_samples(s, gb_h6280_now(&s->cpu));
	gb_oki6295_set_bank(&s->oki[0], ct_bits & 1u);
	gb_oki6295_set_bank(&s->oki[1], (ct_bits >> 1) & 1u);
}

static void ym_set_busy(void *ctx, uint32_t ym_clocks)
{
	gb_sound *s = (gb_sound *)ctx;
	s->ym_busy_end = gb_h6280_now(&s->cpu) + ((uint64_t)ym_clocks * 3ull) / 4ull;
}

static int ym_is_busy(void *ctx)
{
	const gb_sound *s = (const gb_sound *)ctx;
	return gb_h6280_now(&s->cpu) < s->ym_busy_end;
}

/* --- HuC6280 21-bit bus (rohga.cpp: sound_map) --------------------------------------------------------------- */

static uint8_t sound_read8(void *ctx, uint32_t addr)
{
	gb_sound *s = (gb_sound *)ctx;
	addr &= 0x1fffffu;

	if (addr < 0x010000u)
		return s->rom ? s->rom[addr] : 0u;
	if (addr >= 0x1f0000u && addr <= 0x1f1fffu)
		return s->ram[addr - 0x1f0000u];
	if (addr == 0x140000u)
	{
		/* deco146 soundlatch_r: clears IRQ1 and returns latched byte */
		gb_h6280_set_irq(&s->cpu, GB_H6280_IRQ1, 0);
		return s->soundlatch;
	}
	if (addr >= 0x110000u && addr <= 0x110001u)
	{
		advance_samples(s, gb_h6280_now(&s->cpu));
		return gb_ym2151_read(&s->ym, addr & 1u);
	}
	if (addr >= 0x120000u && addr <= 0x120001u)
	{
		advance_samples(s, gb_h6280_now(&s->cpu));
		return gb_oki6295_read(&s->oki[0]);
	}
	if (addr >= 0x130000u && addr <= 0x130001u)
	{
		advance_samples(s, gb_h6280_now(&s->cpu));
		return gb_oki6295_read(&s->oki[1]);
	}
	return 0u;
}

static void sound_write8(void *ctx, uint32_t addr, uint8_t data)
{
	gb_sound *s = (gb_sound *)ctx;
	addr &= 0x1fffffu;

	if (addr >= 0x1f0000u && addr <= 0x1f1fffu)
	{
		s->ram[addr - 0x1f0000u] = data;
		return;
	}
	if (addr >= 0x110000u && addr <= 0x110001u)
	{
		const uint64_t now = gb_h6280_now(&s->cpu);
		advance_samples(s, now);
		gb_ym2151_write(&s->ym, addr & 1u, data);
		if (s->on_ym_write)
			s->on_ym_write(s->hook_ctx, now, (uint8_t)(addr & 1u), data);
		return;
	}
	if (addr >= 0x120000u && addr <= 0x120001u)
	{
		const uint64_t now = gb_h6280_now(&s->cpu);
		advance_samples(s, now);
		gb_oki6295_write(&s->oki[0], data);
		if (s->on_oki_write)
			s->on_oki_write(s->hook_ctx, now, 0, data);
		return;
	}
	if (addr >= 0x130000u && addr <= 0x130001u)
	{
		const uint64_t now = gb_h6280_now(&s->cpu);
		advance_samples(s, now);
		gb_oki6295_write(&s->oki[1], data);
		if (s->on_oki_write)
			s->on_oki_write(s->hook_ctx, now, 1, data);
		return;
	}
}

/* --- Public API ---------------------------------------------------------------------------------------------- */

void gb_sound_init(gb_sound *s, const gb_sound_roms *roms)
{
	memset(s, 0, sizeof(*s));
	s->rom = roms->audiocpu;
	gb_oki6295_init(&s->oki[0], roms->oki1, GB_OKI_ROM_SIZE);
	gb_oki6295_init(&s->oki[1], roms->oki2, GB_OKI_ROM_SIZE);

	const gb_ym2151_intf intf = { s, ym_set_timer, ym_update_irq, ym_write_ct, ym_set_busy, ym_is_busy };
	gb_ym2151_init(&s->ym, &intf);
	gb_h6280_init(&s->cpu, s, sound_read8, sound_write8);
	gb_sound_reset(s);
}

void gb_sound_reset(gb_sound *s)
{
	memset(s->ram, 0, sizeof(s->ram));
	s->soundlatch = 0;
	s->time = 0;
	s->ym_timer_at[0] = UINT64_MAX;
	s->ym_timer_at[1] = UINT64_MAX;
	s->ym_busy_end = 0;
	s->samples = 0;
	s->oki_samples[0] = 0;
	s->oki_samples[1] = 0;
	s->oki_prev[0] = 0.0;
	s->oki_prev[1] = 0.0;
	s->oki_cur[0] = 0.0;
	s->oki_cur[1] = 0.0;

	gb_oki6295_reset(&s->oki[0]);
	gb_oki6295_reset(&s->oki[1]);
	gb_oki6295_set_bank(&s->oki[0], 0);
	gb_oki6295_set_bank(&s->oki[1], 0);
	gb_ym2151_reset(&s->ym);
	gb_h6280_reset(&s->cpu);
}

void gb_sound_run_until(gb_sound *s, uint64_t until_h6280)
{
	while (s->time < until_h6280)
	{
		/* Pick the earliest pending YM2151 timer event at or before until_h6280 */
		uint64_t next = until_h6280;
		if (s->ym_timer_at[0] < next) next = s->ym_timer_at[0];
		if (s->ym_timer_at[1] < next) next = s->ym_timer_at[1];

		if (next > s->time)
		{
			const uint64_t diff = next - s->time;
			const int slice = diff > 0x100000ull ? 0x100000 : (int)diff;
			const int ran = gb_h6280_run(&s->cpu, slice);
			s->time += (uint64_t)ran;
		}

		/* Fire any YM2151 timers that have expired (including timers started mid-slice) */
		for (;;)
		{
			int ev = -1;
			uint64_t ev_time = s->time + 1;
			if (s->ym_timer_at[0] <= s->time && s->ym_timer_at[0] < ev_time) { ev = 0; ev_time = s->ym_timer_at[0]; }
			if (s->ym_timer_at[1] <= s->time && s->ym_timer_at[1] < ev_time) { ev = 1; ev_time = s->ym_timer_at[1]; }
			if (ev < 0)
				break;
			advance_samples(s, ev_time);
			s->ym_timer_at[ev] = UINT64_MAX;
			/* Temporarily align cpu.total_cycles so a re-armed timer schedules from ev_time */
			const uint64_t saved = s->cpu.total_cycles;
			s->cpu.total_cycles = ev_time;
			gb_ym2151_timer_expired(&s->ym, ev);
			s->cpu.total_cycles = saved;
		}
	}

	advance_samples(s, until_h6280);
}

void gb_sound_latch_68k(gb_sound *s, uint8_t value, uint64_t c68k)
{
	const uint64_t t = gb_sound_clock_from_68k(c68k);
	gb_sound_run_until(s, t);
	s->soundlatch = value;
	gb_h6280_set_irq(&s->cpu, GB_H6280_IRQ1, 1);
}

uint32_t gb_sound_ram_hash(const gb_sound *s)
{
	uint32_t hash = 2166136261u;
	for (size_t i = 0; i < sizeof(s->ram); i++)
		hash = (hash ^ s->ram[i]) * 16777619u;
	return hash;
}
