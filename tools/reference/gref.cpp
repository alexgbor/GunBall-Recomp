/**
 *    Name:        gref.cpp
 *    Description: the reference: Gun Ball's original 68000 program, run on MAME 0.289's 68000 core (tools/core's
 *                 vendored copy, unchanged) against this project's board model (runtime/), frame by frame as MAME
 *                 times it
 *    Version:     0.1.0
 *    Created:     27-11-2026
 *
 *    license:BSD-3-Clause
 *    Not part of the game. The timing is MAME's for rohga.cpp's nitrobal: the 68000 at 14 MHz, a frame 1/58 s, the
 *    VBLANK 529 us from its start; MAME's scheduler runs the 68000 to each VBLANK's time (gb_vblank_cycle), then the
 *    screen's VBLANK raises IRQ 6 (irq6_line_assert), which a write to 320004 clears. The autovector acknowledge
 *    waits for the E clock as MAME's default 68000 map makes it (vpa_sync, vpa_after: tools/reference/stub/emu.h).
 *
 *    Usage: gref [options]
 *      --regions FILE    the ROM set's regions (build/gunball.regions: tools/gunball_rom.py --extract)
 *      --frames N        how many frames (VBLANKs) to run (default 600)
 *      --hashes FILE     at each VBLANK, before its IRQ: "frame hash pc" (gb_state_hash, the 68000's CURPC), as
 *                        tools/mame/trace.lua writes MAME's
 *      --dumps FILE      the state's bytes (gb_state_bytes) of every frame, one after another (192 KB a frame: limit
 *                        them with --dumps-from N and --dumps-count M)
 *      --dump FRAME FILE that frame's state bytes
 *      --irqs FILE       each IRQ 6 the 68000 takes: "n cycle pc" (the cycle of its vector's fetch, the PC it left)
 *      --latch FILE      each sound latch write: "cycle value"
 *      --inputs FILE     an input script: "FRAME PORT VALUE" (PORT one of INPUTS, SYSTEM, DSW, DSW3; VALUE hex, as
 *                        the board reads it, active low), applied at that frame's VBLANK, for the frames after;
 *                        "FRAME mADDR VALUE" writes the work RAM's byte at ADDR there (a test's cheat)
 *      --executed FILE   the addresses executed, one per line
 *      --jumps FILE      where each jmp or jsr through a register went: "FROM TO"
 *      --registers       print the registers at every VBLANK
 */
#include "emu.h"
#include "m68000.h"

extern "C" {
#include "gunball/board.h"
#include "gunball/regions.h"
#include "gunball/sound.h"
#include "gunball/video.h"
}

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <set>
#include <string>
#include <vector>

namespace {

class reference_cpu : public m68000_device
{
public:
	reference_cpu() : m68000_device(m_config, "maincpu", nullptr, GB_CPU_CLOCK) {}
	u32 ipc() const { return m_ipc; }
	u32 reg(int n) const { return m_da[n]; }
	u16 sr() const { return m_sr; }

private:
	static inline machine_config m_config;
};

reference_cpu *g_cpu;
u64 g_run_start;       // the board's cycle at the current run's start
int g_run_length;      // the run's budget
bool g_running;

u64 now_cycles()
{
	return g_running ? g_run_start + u64(g_run_length - g_cpu->cycles_left()) : g_run_start;
}

uint64_t board_now() { return now_cycles(); }

std::vector<uint8_t> g_executed(1 << 21);
std::set<std::pair<u32, u32>> g_jumps;
u32 g_previous_pc = 0xFFFFFFFF;
bool g_previous_computed = false;
FILE *g_irqs;
FILE *g_latch;
FILE *g_ym_writes;
FILE *g_oki_writes;
FILE *g_wav;
uint32_t g_wav_frames;
gb_sound *g_sound;
int g_irq_count;

bool computed_jump(u32 pc)
{
	// jmp/jsr (An), (d16,An), (d8,An,Xn): 4E90-4EB7, 4ED0-4EF7 (modes 2, 5, 6)
	if (pc + 1 >= GB_PROGRAM_SIZE)
		return false;
	const u16 op = u16(gb.program[pc] << 8 | gb.program[pc + 1]);
	if ((op & 0xFF80) != 0x4E80)
		return false;
	const int mode = (op >> 3) & 7;
	return mode == 2 || mode == 5 || mode == 6;
}

void on_instruction(offs_t pc)
{
	pc &= 0xFFFFFF;
	g_executed[pc >> 3] |= u8(1u << (pc & 7));
	if (g_previous_computed)
		g_jumps.emplace(g_previous_pc, pc);
	g_previous_pc = pc;
	g_previous_computed = computed_jump(pc);
}

void sync_irq()
{
	static int line = 0;
	if (gb.irq6 != line)
	{
		g_cpu->set_input_line(6, gb.irq6 ? ASSERT_LINE : CLEAR_LINE);
		line = gb.irq6;
	}
}

u16 bus_read(offs_t address, u16 mem_mask)
{
	address &= 0xFFFFFF;
	if (g_irqs && !g_reading_instructions && address == 0x000078)    // IRQ 6's autovector, read as it is taken
		std::fprintf(g_irqs, "%d %llu %06X\n", g_irq_count++, (unsigned long long)now_cycles(), g_cpu->ipc());
	return gb_read16(address, mem_mask);
}

void bus_write(offs_t address, u16 data, u16 mem_mask)
{
	gb_write16(address & 0xFFFFFF, data, mem_mask);
	sync_irq();    // a write to 320004 clears the line
}

// The interrupt acknowledge: MAME's default map for the 68000 (default_autovectors_map) answers every level with
// its autovector, the read waiting for the E clock (vpa_sync) and one cycle after it (vpa_after)
u16 acknowledge(offs_t address, u16 mem_mask)
{
	(void)mem_mask;
	const u64 current = now_cycles();
	u64 access = g_cpu->vpa_sync(address, current);
	if (access < current)
		access = current;
	if (g_cpu->access_before_time(access, current))
		return 0;
	g_cpu->access_after_delay(g_cpu->vpa_after(address));
	return u16(0x18 + ((address >> 1) & 7));
}

void sound_latch(uint8_t value, uint64_t cycle)
{
	if (g_latch)
		std::fprintf(g_latch, "%llu %02x\n", (unsigned long long)cycle, value);
	if (g_sound)
		gb_sound_latch_68k(g_sound, value, cycle);
}

void on_sound_sample(void *, int16_t left, int16_t right)
{
	if (g_wav)
	{
		const uint8_t b[4] = { uint8_t(left), uint8_t(left >> 8), uint8_t(right), uint8_t(right >> 8) };
		std::fwrite(b, 1, 4, g_wav);
		g_wav_frames++;
	}
}

void on_ym_write(void *, uint64_t cycle, uint8_t offset, uint8_t data)
{
	if (g_ym_writes)
		std::fprintf(g_ym_writes, "%llu %u %02x\n", (unsigned long long)cycle, unsigned(offset), unsigned(data));
}

void on_oki_write(void *, uint64_t cycle, int chip, uint8_t data)
{
	if (g_oki_writes)
		std::fprintf(g_oki_writes, "%llu %d %02x\n", (unsigned long long)cycle, chip, unsigned(data));
}

void write_wav_header(FILE *f, uint32_t sample_frames, uint32_t sample_rate)
{
	const uint32_t data_bytes = sample_frames * 4u;
	const uint32_t riff_size = data_bytes + 36u;
	const uint32_t byte_rate = sample_rate * 4u;
	uint8_t h[44] = {
		'R','I','F','F', uint8_t(riff_size), uint8_t(riff_size>>8), uint8_t(riff_size>>16), uint8_t(riff_size>>24),
		'W','A','V','E', 'f','m','t',' ', 16,0,0,0, 1,0, 2,0,
		uint8_t(sample_rate), uint8_t(sample_rate>>8), uint8_t(sample_rate>>16), uint8_t(sample_rate>>24),
		uint8_t(byte_rate), uint8_t(byte_rate>>8), uint8_t(byte_rate>>16), uint8_t(byte_rate>>24),
		4,0, 16,0, 'd','a','t','a',
		uint8_t(data_bytes), uint8_t(data_bytes>>8), uint8_t(data_bytes>>16), uint8_t(data_bytes>>24)
	};
	std::fseek(f, 0, SEEK_SET);
	std::fwrite(h, 1, sizeof(h), f);
}

// The 68000 runs until the board's cycle reaches 'until' (its last step may go past it: MAME's core keeps the
// excess for its next run, m_count_before_instruction_step, so that its time stays the board's)
void run_until(u64 until)
{
	while (g_run_start < until)
	{
		const u64 length = std::min<u64>(until - g_run_start, 1u << 20);
		g_run_length = int(length);
		g_running = true;
		const int ran = g_cpu->run(int(length));
		g_running = false;
		g_run_start += u64(ran);
	}
}

struct change { int frame; std::string port; u32 value; };

std::vector<change> load_inputs(const std::string &path)
{
	std::vector<change> changes;
	std::ifstream in(path);
	if (!in)
	{
		std::cerr << "gref: cannot read " << path << '\n';
		std::exit(1);
	}
	std::string line;
	while (std::getline(in, line))
	{
		int frame;
		char port[32];
		unsigned value;
		if (line.empty() || line[0] == '#')
			continue;
		if (std::sscanf(line.c_str(), "%d %31s %x", &frame, port, &value) == 3)
			changes.push_back({frame, port, value});
	}
	return changes;
}

void apply(const change &c)
{
	if (c.port == "INPUTS") gb.inputs = u16(c.value);
	else if (c.port == "SYSTEM") gb.system = u16(c.value & ~GB_SYSTEM_VBLANK);
	else if (c.port == "DSW") gb.dsw = u16(c.value);
	else if (c.port == "DSW3") gb.dsw3 = u16(c.value);
	else if (c.port[0] == 'm')
	{
		const u32 address = u32(std::strtoul(c.port.c_str() + 1, nullptr, 16));
		const u16 mask = (address & 1) ? 0x00FF : 0xFF00;
		gb_write16(address & ~1u, u16(c.value << ((address & 1) ? 0 : 8)), mask);
	}
	else
		std::cerr << "gref: unknown port " << c.port << '\n';
}

} // namespace

int main(int argc, char **argv)
{
	std::string regions_path = "build/gunball.regions", hashes_path, dumps_path, dump_path, irqs_path, latch_path;
	std::string inputs_path, executed_path, jumps_path, pictures_path;
	std::string sound_hashes_path, ym_writes_path, oki_writes_path, wav_path;
	int frames = 600, dump_frame = -1, dumps_from = 0, dumps_count = 1 << 30, pictures_every = 1;
	bool registers = false, no_stack = false;
	for (int i = 1; i < argc; i++)
	{
		const std::string a = argv[i];
		auto next = [&]() -> std::string {
			if (i + 1 >= argc) { std::cerr << "gref: " << a << " needs a value\n"; std::exit(1); }
			return argv[++i];
		};
		if (a == "--regions") regions_path = next();
		else if (a == "--frames") frames = std::atoi(next().c_str());
		else if (a == "--hashes") hashes_path = next();
		else if (a == "--dumps") dumps_path = next();
		else if (a == "--dumps-from") dumps_from = std::atoi(next().c_str());
		else if (a == "--dumps-count") dumps_count = std::atoi(next().c_str());
		else if (a == "--dump") { dump_frame = std::atoi(next().c_str()); dump_path = next(); }
		else if (a == "--irqs") irqs_path = next();
		else if (a == "--latch") latch_path = next();
		else if (a == "--inputs") inputs_path = next();
		else if (a == "--executed") executed_path = next();
		else if (a == "--jumps") jumps_path = next();
		else if (a == "--pictures") pictures_path = next();
		else if (a == "--pictures-every") pictures_every = std::atoi(next().c_str());
		else if (a == "--sound-hashes") sound_hashes_path = next();
		else if (a == "--ym-writes") ym_writes_path = next();
		else if (a == "--oki-writes") oki_writes_path = next();
		else if (a == "--wav") wav_path = next();
		else if (a == "--registers") registers = true;
		else if (a == "--no-stack") no_stack = true;
		else { std::cerr << "gref: unknown option " << a << '\n'; return 1; }
	}

	gb_regions reg;
	if (const char *err = gb_regions_load(&reg, regions_path.c_str()))
	{
		std::cerr << "gref: " << regions_path << ": " << err << '\n';
		return 1;
	}
	gb_video video;
	bool video_ready = false;
	if (!pictures_path.empty())
	{
		gb_gfx_roms gfx;
		if (gb_regions_gfx(&reg, &gfx) != 0 || gb_video_init(&video, &gfx) != 0)
		{
			std::cerr << "gref: cannot initialize video from " << regions_path << '\n';
			gb_regions_free(&reg);
			return 1;
		}
		video_ready = true;
	}
	gb_sound sound;
	const bool run_sound = !sound_hashes_path.empty() || !ym_writes_path.empty() || !oki_writes_path.empty() || !wav_path.empty();
	if (run_sound)
	{
		gb_sound_roms sroms;
		if (gb_regions_sound(&reg, &sroms) != 0)
		{
			std::cerr << "gref: cannot initialize sound from " << regions_path << '\n';
			if (video_ready) gb_video_free(&video);
			gb_regions_free(&reg);
			return 1;
		}
		gb_sound_init(&sound, &sroms);
		sound.on_sample = !wav_path.empty() ? on_sound_sample : nullptr;
		sound.on_ym_write = !ym_writes_path.empty() ? on_ym_write : nullptr;
		sound.on_oki_write = !oki_writes_path.empty() ? on_oki_write : nullptr;
		g_sound = &sound;
	}
	gb.now = board_now;
	gb.sound_latch = sound_latch;
	gb_board_init(reg.maincpu);
	gb_board_reset();
	std::vector<change> changes;
	if (!inputs_path.empty())
		changes = load_inputs(inputs_path);
	size_t next_change = 0;
	// a script's frame 0 changes are the board's from power-on
	while (next_change < changes.size() && changes[next_change].frame < 0)
		apply(changes[next_change++]);

	FILE *hashes = hashes_path.empty() ? nullptr : std::fopen(hashes_path.c_str(), "w");
	FILE *dumps = dumps_path.empty() ? nullptr : std::fopen(dumps_path.c_str(), "wb");
	FILE *pictures = pictures_path.empty() ? nullptr : std::fopen(pictures_path.c_str(), "wb");
	FILE *sound_hashes = sound_hashes_path.empty() ? nullptr : std::fopen(sound_hashes_path.c_str(), "w");
	g_irqs = irqs_path.empty() ? nullptr : std::fopen(irqs_path.c_str(), "w");
	g_latch = latch_path.empty() ? nullptr : std::fopen(latch_path.c_str(), "w");
	g_ym_writes = ym_writes_path.empty() ? nullptr : std::fopen(ym_writes_path.c_str(), "w");
	g_oki_writes = oki_writes_path.empty() ? nullptr : std::fopen(oki_writes_path.c_str(), "w");
	g_wav = wav_path.empty() ? nullptr : std::fopen(wav_path.c_str(), "wb");
	if (g_wav)
		write_wav_header(g_wav, 0, GB_YM_SAMPLE_RATE);

	reference_cpu cpu;
	g_cpu = &cpu;
	for (int space : { int(AS_PROGRAM), int(AS_OPCODES) })
	{
		cpu.space(space).read16 = bus_read;
		cpu.space(space).write16 = bus_write;
	}
	cpu.space(AS_OPCODES).instructions = true;
	cpu.space(m68000_base_device::AS_CPU_SPACE).read16 = acknowledge;
	cpu.space(m68000_base_device::AS_CPU_SPACE).write16 = bus_write;
	cpu.instruction_hook = on_instruction;
	cpu.log_handler = [](const std::string &message) { std::cerr << message; };
	cpu.start();
	cpu.reset();

	static std::vector<uint8_t> state(GB_STATE_SIZE);
	static std::vector<uint32_t> framebuffer(GB_SCREEN_WIDTH * GB_SCREEN_HEIGHT);
	for (int frame = 0; frame < frames; frame++)
	{
		const u64 vblank_cyc = gb_vblank_cycle(u64(frame) + 1);
		run_until(vblank_cyc);
		if (g_sound)
		{
			gb_sound_run_until_68k(g_sound, vblank_cyc);
			if (sound_hashes)
				std::fprintf(sound_hashes, "%d %08x %04X\n", frame, gb_sound_ram_hash(g_sound), unsigned(g_sound->cpu.pc));
		}
		// the VBLANK: the frame is what the board holds now (MAME's frame notifier runs before the IRQ is raised)
		if (hashes)
			std::fprintf(hashes, "%d %08x %06X\n", frame, no_stack ? gb_state_hash_no_stack() : gb_state_hash(), cpu.ipc());
		if (pictures && pictures_every > 0 && frame % pictures_every == 0)
		{
			gb_video_render(&video, framebuffer.data(), u64(frame));
			std::fwrite(framebuffer.data(), sizeof(uint32_t), framebuffer.size(), pictures);
		}
		const bool dumped = dumps && frame >= dumps_from && frame - dumps_from < dumps_count;
		if (dumped || frame == dump_frame)
		{
			gb_state_bytes(state.data());
			if (dumped)
				std::fwrite(state.data(), 1, state.size(), dumps);
			if (frame == dump_frame)
			{
				FILE *out = std::fopen(dump_path.c_str(), "wb");
				std::fwrite(state.data(), 1, state.size(), out);
				std::fclose(out);
			}
		}
		if (registers)
		{
			std::printf("frame %d cycle %llu PC=%06X SR=%04X", frame, (unsigned long long)g_run_start, cpu.ipc(), cpu.sr());
			for (int r = 0; r < 16; r++)
				std::printf(" %c%d=%08X", r < 8 ? 'D' : 'A', r & 7, cpu.reg(r));
			std::printf("\n");
		}
		while (next_change < changes.size() && changes[next_change].frame <= frame)
			apply(changes[next_change++]);
		gb_vblank_begin();
		sync_irq();
	}

	if (hashes) std::fclose(hashes);
	if (dumps) std::fclose(dumps);
	if (pictures) std::fclose(pictures);
	if (sound_hashes) std::fclose(sound_hashes);
	if (g_irqs) std::fclose(g_irqs);
	if (g_latch) std::fclose(g_latch);
	if (g_ym_writes) std::fclose(g_ym_writes);
	if (g_oki_writes) std::fclose(g_oki_writes);
	if (g_wav) { write_wav_header(g_wav, g_wav_frames, GB_YM_SAMPLE_RATE); std::fclose(g_wav); }
	g_sound = nullptr;
	if (video_ready) gb_video_free(&video);
	gb_regions_free(&reg);
	if (!executed_path.empty())
	{
		FILE *out = std::fopen(executed_path.c_str(), "w");
		std::fprintf(out, "# 68000 addresses executed by gref, one per line\n");
		for (u32 address = 0; address < (1u << 24); address++)
			if (g_executed[address >> 3] & (1u << (address & 7)))
				std::fprintf(out, "%06X\n", address);
		std::fclose(out);
	}
	if (!jumps_path.empty())
	{
		FILE *out = std::fopen(jumps_path.c_str(), "w");
		for (const auto &[from, to] : g_jumps)
			std::fprintf(out, "%06X %06X\n", from, to);
		std::fclose(out);
	}
	return 0;
}
