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
- [x] `README.md` grows with the project (building, playing, verification, release packaging) as Makaimura's did

## M1. The 68000 program, read

- [x] The core's 68000 frontend on this program: `m68000.disassembler` checked against MAME's (`build/bin/oracle_m68k`,
      `python tools/core/konami/reference/compare_m68k_with_mame.py`): the same at all 524288 even offsets of the 1 MB
      and at the 1321600 of the image of every opcode
- [x] Static analysis (`m68000.analysis` through `tools/disassemble.py`: `build/listing/gunball.s`, `report.txt`)
      from the vectors (SSP FFC000, reset PC 077C90, IRQ 6 at 00015A, the other autovectors 000108, traps 000100),
      the code from 000100 (the unused vectors 64-255 hold code), with `symbols.txt` (the state handlers' table at
      00E456 the code reaches through FF9060, and all indexed BRA tables): 71876 instructions (285 KB of the 1 MB),
      998 functions, 279 code tables (4593 entries). Against gref's executed addresses across all 6 scripts (attract
      20000 frames, `walk_fire`, `two_players`, `three_players`, `dips_flip_shot`, `all_stages` 20000 frames covering
      all 5 stages, all 5 Bonus Arenas, Bonus Slot and Ending: `--trace`): 23733/23733 found without traces
      (`missing: 0`), `0` executed addresses inside a decoded instruction
- [x] `symbols.txt`: 2111 named functions (plus 2 `code` attract-loop entry points), 9 hardware I/O registers, 377
      work RAM variables, and 27 thematic `file` modules splitting `src/` along the original ROM linker boundaries
      (`core.c`, `objects.c`, `ui_pf1.c`, `stages.c`, `players.c`, `stage_scripts.c`, `engine_mid.c`, `bosses.c`,
      `enemies_football.c`, `enemies_early.c`, `sprites.c`, `boss_parts.c`, `pinball.c`, `enemies_heavy.c`,
      `boss_ghost.c`, `bonus_slot.c`, `enemies_combat.c`, `enemies_aliens.c`, `enemies_ghost.c`, `enemies_space.c`,
      `enemies_shared.c`, `stage_props.c`, `attract.c`, `frontend.c`, `enemies_space_boss.c`, `name_entry.c`,
      `boot_io.c`): 20 entire modules 100% named (`core.c`, `objects.c`, `ui_pf1.c`, `stages.c`, `players.c`,
      `stage_scripts.c`, `engine_mid.c`, `bosses.c`, `enemies_football.c`, `sprites.c`, `pinball.c`,
      `enemies_heavy.c`, `boss_ghost.c`, `bonus_slot.c`, `enemies_aliens.c`, `stage_props.c`, `attract.c`,
      `frontend.c`, `name_entry.c`, `boot_io.c`), all 295/295 master `00D630` object dispatchers, all 106/106 stage
      script steps, all 5 stage pinball controllers, title/high-score/HUD/score renderers, and Ghost Town /
      Football / Heavy / Aliens / stage-prop entities (77.4% of all function call sites and 89.4% of all RAM/IO refs
      in `src/` named)
- [x] The board model (`runtime/`: `board.c`, the bus of nitrobal_map, the memories, the palette DMA, the sprite
      DMAs, IRQ 6 and its ack, the VBLANK bit; MAME's times in attoseconds: a frame 17241379310344827, a cycle
      71428571428, the VBLANK 529 us) and the DECO 146 (`deco146.c`, after deco146.cpp: its RAM banks, latch, XOR and
      mask, the reversed lines, the magic read XOR; its read table `deco146_table.c`, written from MAME's by
      `tools/make_deco146_table.py`)
- [x] The reference, `gref` (`tools/reference/gref.cpp`): the original program on MAME 0.289's 68000 core
      (`tools/core`'s copy) against the board model, run to each VBLANK's cycle as MAME's scheduler does; the
      autovector acknowledge waiting for the E clock as MAME's default map makes it (vpa_sync, vpa_after: this
      project's copy of the core's stub, `tools/reference/stub/emu.h`, with MAME's access delays); each frame's
      state hash, the IRQs' cycles, the sound latch, the addresses executed, the jumps through registers
- [x] gref against MAME itself (`tools/mame/trace.lua`, `python tools/mame_trace.py`: the state of the work RAM,
      the playfields, rowscroll, sprite RAM and palette at every VBLANK, the PC, every IRQ's cycle, every sound latch
      write's cycle): the same in every frame of the attract mode (20000 frames: 19991 IRQs, 2225 latch writes),
      `walk_fire.txt`, `two_players.txt` (9000 frames each), `three_players.txt` (2500 frames: 0 diffs across CPU,
      81/81 pictures, 70109 YM2151, 1096 OKI) and `dips_flip_shot.txt` (2500 frames: 0 diffs across CPU, 81/81
      flipped pictures, 70129 YM2151, 1126 OKI)
- [x] Input scripts (`tests/controls/*.txt`, `make_basic.py`, `make_coverage.py`): one-player (`walk_fire`), two
      players (`two_players`), three players + Service Coin (`three_players`, `DSW 5FFF`), DIP coverage
      (`dips_flip_shot`, `DSW 223F`: Flip Screen, 2 Credits to Start, Split Chutes, Hardest, 4 Lives, Shot to Start;
      Gun Ball has no test-mode screen, only Service Coin), and multi-stage coverage (`all_stages`, 20000 frames:
      Stages 1-5, all 5 Bonus Arenas, Bonus Slot, and Ending). MAME takes a script's value one notifier early
- [x] Coverage of the program ROM: every address executed across all 6 scripts (23733/23733) is found statically
      (`missing: 0`, `0` mid-instruction)

## M2. The program as timed C

The core's timing-model branch counts the cycles in its decompiler (`m68000/function.py`, `TIMING_MODEL`: every
block starts with `m68k_block(cycles)`), not in `translate.py`: as DonPachi Recomp, the program goes straight to
the decompiler's C, timed, and that C is checked against gref (M6's readable names come on top of it).

- [x] `tools/decompile.py` (the core's `decompile.py` with `DECOMPILER = "m68000.decompile"`, `TIMING_MODEL`,
      `FRAME_WAIT` 00022A) into `src/`: all 4572 functions decompiled cleanly (148339 statements, 0 gotos, 341 tables
      loaded by name, 0 `lost_stack`, 0 `ComputedJump`)
- [x] The stack pointer set from the reset vector where the program starts its main loop again (`movea.l $0.w,
      A7`): a constant of the ROM, the same stack each time (`tools/stack_constants.py`, installed by
      `tools/decompile.py`, also fixing the core's single-register push/pop temporaries, `joined_halves` and
      `split_mixed_slots`); five more traps that would leave the stack unbalanced (`STACK_TRAPS`)
- [x] The tables of BRA the program calls into through an indexed register (`jsr (A6,D0.w)`), plus the state
      dispatcher `00E454` (`jmp (A0)` via `$FF9060` into `state_handlers_e456`): their slots as code in symbols.txt
      (`tools/find_branch_tables.py`), the decompiler taught their targets (`tools/branch_tables.py`, installed by
      `tools/decompile.py`)
- [x] Gun Ball decompiler adaptations (`tools/gunball_adapt.py`, without editing `tools/core`): split work RAM
      excluding the DECO 146 window (`FF4000-FF7FFF`) and `EFFECT_READ_AREAS` so DECO 146 reads stay on the bus;
      zero-initialized entry registers for reset (`077C90`) and IRQ 6 (`00015A`); halt exception handlers
      (`000100`, `00010A-000152`, `stop #$2700`) and `never_back()` so all vector handlers are `void(void)`;
      68000 `DIVU` by constant kept as `m68k_divu`; attract-demo stack unwind (`067BA8-067BAA` -> `0009BE`)
- [x] The protection's traps (`tools/protection_traps.py`): the program checks its ROM (140 places) and the DECO
      146's answers and on a difference branches into the middle of an instruction or into data; the core's tools
      see those branches (295 into instructions or data, 294 to no instruction) go to themselves, proven never
      taken for the ROM's (the ROM holds the value compared), never taken in gref's runs for the others (a target
      gref executes is never taken for a trap: the game hides instructions inside others on purpose too). The
      disassembler still matches MAME's at every offset
- [x] symbols.txt's tables bounded where the analysis reads past a 0 (`00AB72` done; verified: 0 of 279 tables still
      contain a 0 entry)
- [x] The runtime (`runtime/`): the bus, the reversed work RAM (`gb_work_ram_at`), the DECO 146, IRQ 6 and its ack,
      the DMA triggers, the board's time (14 MHz, MAME's 58 Hz attosecond VBLANKs and `vpa_sync`/`vpa_after` E-clock
      delay), `m68000/cpu.h`, `m68000/ops.h`, `game/support.h`, `host/tasks.h`/`tasks.c`, `gunball/program.h`,
      `game_program.c`
- [x] `gb_headless` (`ports/headless/main.c`, `tools/check_translation.py`): verified against gref (no-stack hash):
      attract 20000 frames: 19989/20000 identical (100% of 18253 idle frames, 1736/1747 slowdown snapshots), all
      19991 IRQs on the same frames, all 2225 sound latch writes identical (max delta 34 cycles); `two_players`
      9000 frames: 8973/9000 identical (all 103 latch writes identical), differing only on 1 mid-instruction slowdown
      snapshot (1138) and 26 frames (1902-1927) from Data East's original `00793A`/`007E98` signed `adda.w #$f800`
      bug reading the 68000 stack at `00FFBFxx` (same in `walk_fire` from frame 1853, identical 0..1852; documented in
      `docs/hardware.md`)
- [x] Slowdown: frames that run long miss the VBLANK, the same frames as MAME's 68000 (1747 slowdown frames in 20000
      frames of attract mode)

## M3. The picture

- [x] The DECO16IC tilemaps (after `deco16ic.cpp`, `runtime/src/video.c`): pf1-pf4, 8×8 and 16×16, rowscroll/colscroll,
      banks, flip (including MAME's pre-flipped `tilemap_t::pixmap()` under `tilemap_12_combine_draw`); pf3+pf4 as one
      8 bpp layer
- [x] The sprite chips (after `decospr.cpp`, the alt format), their buffers and DMAs, blink parity (`frame_number & 1`);
      chip 2's alpha at 50% (`alpha_blend_r32(..., 0x80)`)
- [x] The palette (RGB 888, the DMA at 390008), the priority register and `mixnitroballlayer` (behind `gb_accuracy_mode`
      so MAME mode stays exact and board mode can add `jn-00.17l`)
- [x] The picture against MAME 0.289, pixel for pixel (`tools/mame_trace.py --pictures`, shared region loader
      `runtime/src/regions.c`, `--pictures` in `gref` and `gb_headless`): attract 6000 frames (every 31: 194/194
      identical in both `gref` and `gb_headless`), `walk_fire.txt` (4500 frames: 146/146), `two_players.txt`
      (4500 frames: 146/146), Flip Screen DIP ON (`7FBF`, 1800 frames: 59/59)

## M4. The sound

- [x] The HuC6280 (`runtime/src/h6280.c`, C11 interpreter after MAME 0.289's `h6280.cpp`): all 256 opcodes, MPR0-7,
      internal timer (`0x1FEC00-0x1FEFFF`), IRQ1/IRQ2/TIMER/NMI with 1-instruction `irq_pending` delay, T-flag ALU
      ops, BCD ADC/SBC, block transfers (`TII`/`TDD`/`TIN`/`TIA`/`TAI`), `CSH`/`CSL` (optional future AOT
      translation in `tools/h6280/` if ever needed)
- [x] YM2151 (`runtime/src/ym2151.c`, C11 after ymfm's OPM, BSD-3-Clause; verified sample-for-sample against
      vendored `tools/reference/mame/ymfm` by `build/bin/ymcheck`: 131072 stereo samples, 0 diffs), the two OKI
      M6295s (`runtime/src/oki6295.c`, after `okim6295.cpp` & `okiadpcm.cpp`) and their 256 KB banks from the
      YM2151's CT port (`runtime/src/sound.c`)
- [x] The sound against MAME 0.289 (`tools/mame_trace.py --sound` and `tools/compare_mame_sound.py`):
      - Attract 2000 frames (both `gref` and `gb_headless`): 2000/2000 HuC6280 RAM hashes & PCs, 51899/51899 YM2151
        writes, 637/637 OKI M6295 writes identical to the exact HuC6280 cycle (0 diffs)
      - `walk_fire.txt` 4500 frames: 4500/4500 RAM hashes & PCs, 124645/124645 YM2151 writes, 2218/2218 OKI writes
        (0 diffs); `two_players.txt` 4500 frames: 4500/4500 RAM hashes & PCs, 124599/124599 YM2151 writes, 2149/2149
        OKI writes (0 diffs)
      - 25 s stereo WAV vs MAME `-wavwrite -samplerate 48000` (both `gref` and `gb_headless`): `corr = 0.995241`
        (`0.9919-0.9996` per second, residue `-20.2 dB`)

## M5. The window (`ports/sdl2/`, Makaimura's features)

- [x] The game in a window (`build/bin/gunball`), vertical (ROT270, 240×320), 3:4 or square pixels, fit/integer/stretch,
      sharp integer prescale or smooth; keyboard and up to three gamepads for three players; stereo 55.937 kHz -> 48 kHz
      Kaiser sinc resampled audio; direct ROM `.zip`/folder loader with C11 DECO 56 / DECO 74 decryption
      (`runtime/src/rom_set.c`, `inflate.c`, `decocrpt_table.c`)
- [x] `gunball.ini`, the in-game menu and side HUD gadgets rendered in Gun Ball's own 8×8 ROM font (live HI-SCORE,
      CREDITS, P1/P2/P3 scores/lives/balls, 58 Hz speedrun timer, live joystick & button gadgets, board mode & FPS,
      60-frame IRQ 6 slowdown graph, contextual menu help), all 10 DIP switches, replays (`replays/*.inp`), high score
      persistence (`gunball.hi`), TATE vertical CRT (`scanlines`, `arcade`, `pvm`), lossless AVI recording (`F12`),
      and the ROM drag-and-drop window (`rom_drop.c`)
- [x] M5 polish (at parity with Makaimura Recomp): deterministic save states (`runtime/src/state.c`, 8 slots
      `F5`/`F6`/`F7`, `tools/check_states.py`: 800/800 frames, 22649 YM2151 writes, 558 OKI writes, 0 diffs),
      Practice / Stage Select mode (all 5 stages with custom lives & balls), MP4 window recording
      (`ports/sdl2/view.c`, `encoder.c`: H.264 + stereo AAC 1080p/1440p via Windows Media Foundation or ffmpeg,
      plus lossless `BOARD AVI`), GitHub Releases auto-updater (`ports/sdl2/updater.c`), and Windows + Linux Docker
      release packaging (`tools/make_release.ps1`, `tools/linux/`, `CHANGELOG.md`, `ports/sdl2/release/`)

## M6. The readable C

- [~] The program decompiled (`m68000/decompile.py`): all 4572 functions decompiled cleanly (0 gotos, 341 tables)
      into 27 thematic C modules, with 2111 named functions (20 modules 100% named: every core, engine, UI/PF1,
      player, stage, script, boss, ghost-boss, sprite, pinball, bonus, attract, frontend, name-entry, boot/I/O,
      stage-prop, football, heavy, and aliens module; plus all 295/295 `00D630` object dispatchers and 106/106 stage
      script steps), 9 I/O registers, and 377 work RAM variables in `symbols.txt` (77.4% of all function call sites
      and 89.4% of all RAM/IO references named), verified against gref (`attract`, `three_players`, `dips_flip_shot`,
      `check_states.py` 0 diffs, `check_prom.py` 0 diffs, 23733/23733 static coverage); ongoing: naming individual
      per-stage enemy/boss-part sub-states in the remaining 7 modules (`symbols.txt`)

## Board mode (`docs/accuracy.md`): what MAME gets wrong

MAME's Nitro Ball is `MACHINE_IMPERFECT_GRAPHICS` ("blending, priority function wrong"). Without the board, a fix
needs evidence:

- [x] **The priority PROM `jn-00.17l`**, which MAME loads and does not use: decoded all 10 address lines (`A9..A0`)
      and 4 output lines (`D3..D0`), verified analytically against 1022/1024 entries (`tools/check_prom.py`), wired
      directly into Board mode (`runtime/src/video.c` `mix_board_prom`, behind `GB_ACCURACY_BOARD`), cross-checked
      against MAME across 3650 consecutive attract frames + `walk_fire` + 20k attract frames (0 pixel diffs on all
      exercised scenes; exact divergences for `priority == 0x20` `SPR1 pri 1/7` and `pri 3` documented in
      `docs/accuracy.md`)
- [x] The sprites' buffering: checked Gun Ball's VBLANK IRQ 6 handler (`func_00015A`): both sprite DMAs
      (`0x350000`/`0x370000`), palette DMA (`0x390008`), and all playfield scroll writes (`func_0004F4`) happen in
      the same VBLANK IRQ, so sprites and playfields scan out together with 0 relative lag (`docs/accuracy.md`)
- [ ] Recordings of the real board (videos of a PCB: later stages/bosses where `0x320000 = 0x20` or `SPR1 pri 1/3/7`
      overlap `SPR2`) to confirm Board mode in scenes not covered by attract mode
- [ ] Facts from published research on the DECO-16 board (the FPGA cores' notes: chip 2's alpha in the sprite chip
      itself, at half strength), used as facts only
- [ ] The screen's real timing (MAME has 58 Hz and no raw parameters): from a recording or a PCB measurement
- [ ] The DECO 146: any difference between MAME's model and the chip that the program shows (the FPGA core's notes
      speak of unresolved 146 issues in another game)
