-- license:BSD-3-Clause
-- Name:        trace.lua
-- Description: MAME's own run of Gun Ball, frame by frame, for the reference (gref) and the port to be checked
--              against: at each frame (MAME's frame notifier: the screen's VBLANK, before its IRQ 6) a hash of the
--              board's state as gref's gb_state_hash takes it, and the 68000's PC
-- Version:     0.1.0
-- Created:     27-11-2026
--
-- Run by tools/mame_trace.py, which sets these environment variables:
--   GB_OUT       the output file (one line a frame: "frame hash pc")
--   GB_FRAMES    how many frames
--   GB_INPUTS    an input script (gref's format: "FRAME PORT VALUE", PORT one of INPUTS, SYSTEM, DSW, DSW3, the value
--                as the board reads it, active low) (optional)
--   GB_DUMPS     a file for the state's bytes of frames GB_DUMPS_FROM to GB_DUMPS_FROM + GB_DUMPS_COUNT - 1 (optional)
--   GB_IRQS      a file for each IRQ 6 taken: "n cycle pc", the cycle of its autovector's fetch (68000 cycles)
--   GB_LATCH     a file for each sound latch write: "cycle value" (the 68000's write to the DECO 146's port 0x64)
--   GB_PICTURES, GB_PICTURES_EVERY   a file for every Nth frame's picture (screen:pixels()) (optional)
--   GB_SOUND     a file for the HuC6280's 8 KB RAM hash and PC at each frame: "frame hash pc" (optional)
--   GB_YM        a file for every YM2151 write: "h6280_cycle offset value" (optional)
--   GB_OKI       a file for every OKI M6295 write: "h6280_cycle chip value" (optional)
local out_path = os.getenv("GB_OUT")
local frames = tonumber(os.getenv("GB_FRAMES") or "600")
local inputs_path = os.getenv("GB_INPUTS")
local dumps_path = os.getenv("GB_DUMPS")
local dumps_from = tonumber(os.getenv("GB_DUMPS_FROM") or "0")
local dumps_count = tonumber(os.getenv("GB_DUMPS_COUNT") or "1000000000")
local pictures_path = os.getenv("GB_PICTURES")
local pictures_every = tonumber(os.getenv("GB_PICTURES_EVERY") or "0")
local sound_path = os.getenv("GB_SOUND")
local ym_path = os.getenv("GB_YM")
local oki_path = os.getenv("GB_OKI")

local machine = manager.machine
local cpu = machine.devices[":maincpu"]
local audiocpu = machine.devices[":audiocpu"]
local space = cpu.spaces["program"]
local audiospace = audiocpu and audiocpu.spaces["program"] or nil
local screen = machine.screens[":screen"]
local out = assert(io.open(out_path, "w"))
local dumps = dumps_path and assert(io.open(dumps_path, "wb")) or nil
local pictures = pictures_path and assert(io.open(pictures_path, "wb")) or nil
local sound_out = sound_path and assert(io.open(sound_path, "w")) or nil

-- MAME's time in the 68000's or HuC6280's cycles, as its scheduler counts them
local CLOCK = 14000000
local ATTOS_PER_CYCLE = 1000000000000000000 // CLOCK
local function cycles(time)
	local whole = time.seconds * 1000000000000000000 - time.seconds * CLOCK * ATTOS_PER_CYCLE
	return time.seconds * CLOCK + (whole + time.attoseconds) // ATTOS_PER_CYCLE
end
local HCLOCK = 2685000
local HATTOS = 1000000000000000000 // HCLOCK
local function hcycles(time)
	local whole = time.seconds * 1000000000000000000 - time.seconds * HCLOCK * HATTOS
	return time.seconds * HCLOCK + (whole + time.attoseconds) // HATTOS
end

if ym_path and audiospace then
	gb_ym = assert(io.open(ym_path, "w"))
	gb_ym_tap = audiospace:install_write_tap(0x110000, 0x110001, "gb_ym", function(offset, data, mask)
		gb_ym:write(string.format("%d %d %02x\n", hcycles(machine.time), offset & 1, data & 0xff))
	end)
end
if oki_path and audiospace then
	gb_oki = assert(io.open(oki_path, "w"))
	gb_oki1_tap = audiospace:install_write_tap(0x120000, 0x120001, "gb_oki1", function(offset, data, mask)
		gb_oki:write(string.format("%d 0 %02x\n", hcycles(machine.time), data & 0xff))
	end)
	gb_oki2_tap = audiospace:install_write_tap(0x130000, 0x130001, "gb_oki2", function(offset, data, mask)
		gb_oki:write(string.format("%d 1 %02x\n", hcycles(machine.time), data & 0xff))
	end)
end

-- (globals: a tap is removed once nothing refers to it)
local irqs_path = os.getenv("GB_IRQS")
if irqs_path then
	gb_irqs = assert(io.open(irqs_path, "w"))
	gb_irq_count = 0
	gb_irq_tap = space:install_read_tap(0x78, 0x7b, "gb_irq", function(offset, data, mask)
		if offset == 0x78 then
			gb_irqs:write(string.format("%d %d %06X\n", gb_irq_count, cycles(machine.time), cpu.state["CURPC"].value))
			gb_irq_count = gb_irq_count + 1
		end
	end)
end
local latch_path = os.getenv("GB_LATCH")
if latch_path then
	gb_latch = assert(io.open(latch_path, "w"))
	-- a write to the DECO 146's window reaches its port 0x64 (the sound latch) when its address, as rohga.cpp's
	-- ioprot_w and the chip's reversed lines make it (gb_deco146_write), ends in 0x64
	gb_latch_tap = space:install_write_tap(0xff4000, 0xff7fff, "gb_latch", function(offset, data, mask)
		local word = ((offset & 0x7fe) >> 1)
		local reversed = 0
		for bit = 0, 9 do
			if (word >> bit) & 1 == 1 then
				reversed = reversed | (1 << (9 - bit))
			end
		end
		if ((reversed << 1) & 0xff) == 0x64 then
			gb_latch:write(string.format("%d %02x\n", cycles(machine.time), data & 0xff))
		end
	end)
end

-- the input script: at each listed frame, a port's value (active low) becomes the presses of its fields
local changes = {}
if inputs_path then
	for line in io.lines(inputs_path) do
		local frame, port, value = line:match("^(%-?%d+)%s+(%a[%w]*)%s+(%x+)")
		if frame then
			table.insert(changes, { frame = tonumber(frame), port = ":" .. port:upper(), value = tonumber(value, 16) })
		end
	end
end
local next_change = 1

local function apply(change)
	local port = machine.ioport.ports[change.port]
	if not port then
		emu.print_error("trace.lua: no port " .. change.port)
		return
	end
	for _, field in pairs(port.fields) do
		if change.port == ":DSW" then
			field.user_value = change.value & field.mask
		elseif not (change.port == ":SYSTEM" and field.mask == 0x8) then    -- (the VBLANK bit is the screen's)
			-- active low: a 0 bit is pressed
			local pressed = (change.value & field.mask) == 0
			field:set_value(pressed and 1 or 0)
		end
	end
end

-- the state, in gb_state_hash's order: FNV-1a over its 32-bit big-endian words
local RANGES = {
	{ 0xFEC000, 0xFF3FFF }, { 0xFF8000, 0xFFFFFF }, { 0x200000, 0x20FFFF },
	{ 0x340000, 0x3407FF }, { 0x360000, 0x3607FF }, { 0x380000, 0x381FFF },
}
local function state(dumping)
	local hash = 2166136261
	local parts = {}
	for _, range in ipairs(RANGES) do
		local bytes = space:read_range(range[1], range[2], 8)
		for i = 1, #bytes, 4 do
			hash = ((hash ~ string.unpack(">I4", bytes, i)) * 16777619) & 0xFFFFFFFF
		end
		if dumping then
			parts[#parts + 1] = bytes
		end
	end
	return hash, parts
end

-- the DIP switches from a script's negative frames, before the first frame runs
while next_change <= #changes and changes[next_change].frame < 0 do
	apply(changes[next_change])
	next_change = next_change + 1
end

local count = 0
gb_trace_subscription = emu.add_machine_frame_notifier(function()
	if count >= frames then
		return
	end
	local dumping = dumps and count >= dumps_from and count - dumps_from < dumps_count
	local hash, parts = state(dumping)
	out:write(string.format("%d %08x %06X\n", count, hash, cpu.state["CURPC"].value))
	if dumping then
		dumps:write(table.concat(parts))
	end
	if pictures and count >= 1 and (count - 1) % pictures_every == 0 then
		pictures:write((screen:pixels()))
	end
	if sound_out and audiospace then
		local sbytes = audiospace:read_range(0x1F0000, 0x1F1FFF, 8)
		local shash = 2166136261
		for i = 1, #sbytes do
			shash = ((shash ~ string.byte(sbytes, i)) * 16777619) & 0xFFFFFFFF
		end
		sound_out:write(string.format("%d %08x %04X\n", count, shash, audiocpu.state["PC"].value))
	end
	-- the inputs: a script's FRAME is the VBLANK after which the board reads the new value (gref applies it
	-- there). MAME takes a field's new value into its port in its frame update, before this notifier, so a value
	-- set now is read from the next VBLANK on: it is set one notifier early (checked: walk_fire.txt's coin)
	while next_change <= #changes and changes[next_change].frame <= count + 1 do
		apply(changes[next_change])
		next_change = next_change + 1
	end
	count = count + 1
	if count >= frames then
		out:close()
		if dumps then dumps:close() end
		if pictures then pictures:close() end
		if sound_out then sound_out:close() end
		if gb_ym then gb_ym:close() end
		if gb_oki then gb_oki:close() end
		if gb_irqs then gb_irqs:close() end
		if gb_latch then gb_latch:close() end
		machine:exit()
	end
end)
