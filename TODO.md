# Gun Ball Recomp: the plan

Roughly in order; each milestone is checked against the reference before it is ticked. `[x]` done, `[~]` started.
The model is Makaimura Recomp's plan (`D:/repositories/Makaimura-Recomp/TODO.md`), on a bigger board.

## M0. The repository

- [x] Repository, `AGENTS.md`, this plan, `docs/hardware.md`, `.gitignore` (nothing from the ROM), `LICENSE`
      (BSD-3-Clause, as the sibling projects)
- [x] The board identified: Gun Ball is MAME's `gunball`, the Japanese clone of Nitro Ball (`nitrobal`, Data East
      1992, DE-0358-3), driver `src/mame/dataeast/rohga.cpp`
- [x] arcade-decomp as `tools/core` (CapsLock4284/arcade-decomp, `timing-model`: the 68000's lift, timing,
      translation and decompiler, as DonPachi Recomp's; cheviman's `main` has only the 68000's disassembler and
      analysis)
- [x] The ROM set: `tools/gunball_rom.py` (gunball and its parent nitrobal: CRC32, SHA-1, regions; the graphics
      decrypted by decocrpt.cpp's tables, read from the vendored file); all 22 files there; `--extract` writes
      `build/gunball.regions`, its 10 regions the same as MAME's in memory byte for byte (dumped by a Lua script)
- [x] MAME 0.289 at `D:/repositories/mame0289` (official x64 build, SHA-256 checked): "romset gunball [nitrobal]
      is good"; the attract mode runs
- [ ] `README.md` grows with the project (building, playing) as Makaimura's did

## M1. The 68000 program, read

- [ ] The core's 68000 frontend on this program: `m68000.disassembler` checked against MAME's (`oracle_m68k`,
      `konami/reference/compare_m68k_with_mame.py`) at every even offset of the 1 MB
- [~] Static analysis (`m68000.analysis` through `tools/disassemble.py`: `build/listing/gunball.s`, `report.txt`)
      from the vectors (SSP FFC000, reset PC 077C90, IRQ 6 at 00015A, the other autovectors 000108, traps 000100),
      with no symbols yet: 58610 instructions (231 KB of the 1 MB), 756 functions, 270 code tables (4442 entries);
      to do: `symbols.txt`, the jumps through registers, checked against the reference's executed addresses
- [ ] `symbols.txt`: the boot, the IRQ 6 handler, the main loop, the DECO 146's accesses, the object handlers
- [ ] The reference, `gref`: the original program on MAME 0.289's 68000 core against this project's board model
      (MAME's video and sound devices vendored around it, as the core's `kref`/`s32ref`): each frame's state hash,
      the addresses executed, the jumps through registers
- [ ] The DECO 146 modelled (after `deco146.cpp`: its tables, the address scramble, the magic read XOR, the latch)
      and checked: gref's boot and attract mode the same as MAME's (`tools/mame/trace.lua`, `tools/mame_trace.py`:
      the bus at every VBLANK)
- [ ] Input scripts (`tests/controls/*.txt`): a coin and a game, two players, three players (DIP), the service
      mode, the DIPs; then scenes for the code never run (coverage), as Makaimura's
- [ ] Coverage of the program ROM: every address the reference runs is found statically

## M2. The translation (the program as C, an instruction at a time)

- [ ] `translate.py` (the core's `m68000/translate.py`, `TIMING_MODEL`: every instruction's cycles and interrupt
      point, as DonPachi's slowdown) into `build/generated/program`
- [ ] The runtime (`runtime/`): the bus, the work RAM, the DECO 146, the IRQ 6 and its ack, the DMA triggers, the
      board's time (14 MHz, MAME's 58 Hz frame)
- [ ] `gb_headless`: the translation against gref, frame by frame (state, bus at the IRQs), every script
- [ ] Slowdown: frames that run long miss the VBLANK, the same frames as MAME's 68000

## M3. The picture

- [ ] The DECO16IC tilemaps (after `deco16ic.cpp`): pf1-pf4, 8×8 and 16×16, rowscroll, banks, flip; pf3+pf4 as one
      8 bpp layer
- [ ] The sprite chips (after `decospr.cpp`, the alt format), their buffers and DMAs; chip 2's alpha at 50%
- [ ] The palette (RGB 888, the DMA at 390008), the priority register and `mixnitroballlayer`
- [ ] The picture against MAME's, pixel for pixel, every script (`mame_trace.py --pictures`)

## M4. The sound

- [ ] The HuC6280 (`tools/h6280/`, written for this game: decoder and disassembler checked against MAME's
      `6280dasm`, analysis, lift, timing, translation), its MPRs, timer and IRQs; or first MAME's core interpreted
      in the runtime, translated later
- [ ] YM2151 (after ymfm's OPM, BSD-3-Clause), the two OKI M6295s (after `okim6295.cpp`, `okiadpcm.cpp`) and their
      banks from the YM2151's CT port
- [ ] The sound against MAME's, sample for sample (gsound: MAME's HuC6280 and ymfm, as Makaimura's)

## M5. The window (`ports/sdl2/`, Makaimura's features)

- [ ] The game in a window, vertical (rotated), 4:3 or square pixels; keyboard and gamepads for three players
- [ ] `gunball.ini`, the menu, the DIP switches, save states, replays, high scores, the CRT look, recording, side
      panels for a wide window, the ROM drop window, updates, releases (Windows and Linux)

## M6. The readable C

- [ ] The program decompiled (`m68000/decompile.py`): functions, variables, every name; checked frame by frame like
      the translation and each function on its own; the releases run it

## Board mode (`docs/accuracy.md`): what MAME gets wrong

MAME's Nitro Ball is `MACHINE_IMPERFECT_GRAPHICS` ("blending, priority function wrong"). Without the board, a fix
needs evidence:

- [ ] **The priority PROM `jn-00.17l`**, which MAME loads and does not use: its 1024 4-bit values are a regular
      table (64-entry rows, mirrored quadrants, values 1-13): find which lines address it (the priority register,
      the layers' and sprite chips' opaque bits, the sprites' priority bits) and which source each value picks,
      against what the program writes to 320000 and the sprites' priority bits in each scene; then mix by it
- [ ] The sprites' buffering: MAME's own note says the real board has no sprite lag (triple buffered); check what
      the program expects (when it writes 350000/370000 against the VBLANK)
- [ ] Recordings of the real board (videos of a PCB: the attract mode, the stages' known glitches in MAME) to
      compare scenes where MAME's priorities look wrong
- [ ] Facts from published research on the DECO-16 board (the FPGA cores' notes: chip 2's alpha in the sprite chip
      itself, at half strength), used as facts only
- [ ] The screen's real timing (MAME has 58 Hz and no raw parameters): from a recording or a PCB measurement
- [ ] The DECO 146: any difference between MAME's model and the chip that the program shows (the FPGA core's notes
      speak of unresolved 146 issues in another game)
