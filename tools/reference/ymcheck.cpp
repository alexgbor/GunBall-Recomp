/**
 *    Name:        ymcheck.cpp
 *    Description: verifies runtime/src/ym2151.c sample-for-sample against Aaron Giles's vendored ymfm::ym2151
 *                 (tools/reference/mame/ymfm) across all 8 algorithms, LFO waveforms, AM/PM, noise, detune/detune2,
 *                 and timers A/B + CSM
 *    Version:     0.1.0
 *    Created:     27-11-2026
 *
 *    license:BSD-3-Clause
 */
#include "ymfm_opm.h"

extern "C" {
#include "gunball/ym2151.h"
}

#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace {

struct ref_intf : public ymfm::ymfm_interface {
	int32_t timer_dur[2] = { -1, -1 };
	int irq = 0;
	uint8_t ct = 0;
	uint32_t busy = 0;

	void ymfm_sync_mode_write(uint8_t data) override { m_engine->engine_mode_write(data); }
	void ymfm_sync_check_interrupts() override { m_engine->engine_check_interrupts(); }
	void ymfm_set_timer(uint32_t tnum, int32_t duration) override { timer_dur[tnum] = duration; }
	void ymfm_update_irq(bool asserted) override { irq = asserted ? 1 : 0; }
	void ymfm_external_write(ymfm::access_class type, uint32_t, uint8_t data) override {
		if (type == ymfm::ACCESS_IO) ct = data;
	}
	void ymfm_set_busy_end(uint32_t clocks) override { busy = clocks; }
	bool ymfm_is_busy() override { return busy != 0; }
	void expire(uint32_t tnum) { m_engine->engine_timer_expired(tnum); }
};

struct c_state {
	int32_t timer_dur[2] = { -1, -1 };
	int irq = 0;
	uint8_t ct = 0;
	uint32_t busy = 0;
};

void c_set_timer(void *ctx, int tnum, int32_t dur) { static_cast<c_state *>(ctx)->timer_dur[tnum] = dur; }
void c_update_irq(void *ctx, int a) { static_cast<c_state *>(ctx)->irq = a; }
void c_write_ct(void *ctx, uint8_t ct) { static_cast<c_state *>(ctx)->ct = ct; }
void c_set_busy(void *ctx, uint32_t clks) { static_cast<c_state *>(ctx)->busy = clks; }
int c_is_busy(void *ctx) { return static_cast<c_state *>(ctx)->busy != 0; }

uint32_t rng_state = 0x12345678u;
uint32_t next_rng() {
	rng_state = rng_state * 1664525u + 1013904223u;
	return rng_state;
}

} // namespace

int main()
{
	ref_intf ri;
	ymfm::ym2151 ref(ri);
	ref.reset();

	c_state cs;
	gb_ym2151_intf ci = { &cs, c_set_timer, c_update_irq, c_write_ct, c_set_busy, c_is_busy };
	gb_ym2151 dut;
	gb_ym2151_init(&dut, &ci);

	auto write_both = [&](uint8_t reg, uint8_t data) {
		ref.write(0, reg);
		ref.write(1, data);
		gb_ym2151_write(&dut, 0, reg);
		gb_ym2151_write(&dut, 1, data);
		if (ri.irq != cs.irq || ri.ct != cs.ct || ri.timer_dur[0] != cs.timer_dur[0] || ri.timer_dur[1] != cs.timer_dur[1])
		{
			std::fprintf(stderr, "ymcheck: side-effect mismatch on reg %02X=%02X\n", reg, data);
			std::exit(1);
		}
	};

	uint64_t total_samples = 0;
	for (int round = 0; round < 32; round++)
	{
		/* Program all 8 channels with varied algorithms, feedback, LFO, AM/PM, detune, detune2, noise */
		write_both(0x01, (round % 5 == 0) ? 0x02 : 0x00);
		write_both(0x01, 0x00);
		write_both(0x0f, (round & 1) ? uint8_t(0x80 | (round & 0x1f)) : 0x00);
		write_both(0x18, uint8_t(0x60 + round * 5));
		write_both(0x19, uint8_t((round * 11) & 0x7f));
		write_both(0x19, uint8_t(0x80 | ((round * 13) & 0x7f)));
		write_both(0x1b, uint8_t(((round & 3) << 6) | (round & 3)));
		write_both(0x10, uint8_t(round * 7));
		write_both(0x11, uint8_t(round & 3));
		write_both(0x12, uint8_t(0x80 + round * 3));
		write_both(0x14, uint8_t(0x3f | ((round & 4) ? 0x80 : 0x00)));

		for (int c = 0; c < 8; c++)
		{
			write_both(uint8_t(0x20 + c), uint8_t(0xc0 | (((c + round) & 7) << 3) | ((c + round) & 7)));
			write_both(uint8_t(0x28 + c), uint8_t((next_rng() >> 16) & 0x7f));
			write_both(uint8_t(0x30 + c), uint8_t((next_rng() >> 16) & 0xfc));
			write_both(uint8_t(0x38 + c), uint8_t((((round + c) & 7) << 4) | ((round + c) & 3)));
			for (int slot = 0; slot < 4; slot++)
			{
				const uint8_t o = uint8_t(c + slot * 8);
				write_both(uint8_t(0x40 + o), uint8_t((next_rng() >> 16) & 0x7f));
				write_both(uint8_t(0x60 + o), uint8_t((next_rng() >> 18) & 0x3f));
				write_both(uint8_t(0x80 + o), uint8_t(0x10 | ((next_rng() >> 16) & 0xcf)));
				write_both(uint8_t(0xa0 + o), uint8_t((next_rng() >> 16) & 0x9f));
				write_both(uint8_t(0xc0 + o), uint8_t((next_rng() >> 16) & 0xdf));
				write_both(uint8_t(0xe0 + o), uint8_t((next_rng() >> 16) & 0xff));
			}
			write_both(0x08, uint8_t(0x78 | c));
		}

		for (int s = 0; s < 4096; s++)
		{
			if (s == 1000)
			{
				ri.expire(0);
				gb_ym2151_timer_expired(&dut, 0);
			}
			if (s == 2000)
			{
				ri.expire(1);
				gb_ym2151_timer_expired(&dut, 1);
			}
			if (s == 2500)
			{
				for (int c = 0; c < 8; c++)
					write_both(0x08, uint8_t(c)); /* key off */
			}
			ymfm::ym2151::output_data rout;
			int32_t cout[2];
			ref.generate(&rout, 1);
			gb_ym2151_generate(&dut, cout);
			total_samples++;
			if (rout.data[0] != cout[0] || rout.data[1] != cout[1] || ref.read_status() != gb_ym2151_read_status(&dut))
			{
				std::fprintf(stderr, "ymcheck: MISMATCH at round %d sample %d: ref=(%d,%d,st=%02X) dut=(%d,%d,st=%02X)\n",
					round, s, rout.data[0], rout.data[1], ref.read_status(),
					cout[0], cout[1], gb_ym2151_read_status(&dut));
				return 1;
			}
		}
	}

	std::printf("ymcheck: %llu stereo samples identical to ymfm::ym2151 (0 diffs)\n", (unsigned long long)total_samples);
	return 0;
}
