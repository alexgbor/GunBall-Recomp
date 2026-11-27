# AGENTS.md — working on Gun Ball Recomp

Instructions for any agent (or person) working in this repository. Read this first, then `TODO.md`.

## The goal

A native PC port of Data East's 1992 arcade **Gun Ball** (the Japanese *Nitro Ball*, MAME's `gunball`) that is
**faithful to the original board**: the game's own 68000 program, translated ahead of time into C (then decompiled
into readable C), running on a model of the board, doing exactly what the arcade does, frame for frame, its
slowdown, its picture and its sound included. Not an emulator, not a remake. The same approach as the sibling
projects [Makaimura Recomp](https://github.com/alexgbor/Makaimura-Recomp) (`D:/repositories/Makaimura-Recomp`, the
model to follow for layout, tools, checks and the window's features) and
[DonPachi Recomp](https://github.com/CapsLock4284/DonPachi-Recomp) (a 68000 game on the same core).

"Faithful" is measured, never assumed: every claim of fidelity is backed by a check against MAME (its CPU cores
running the original program, and MAME itself for the picture and the sound).

## Hard rules

1. **No ROM data in the repository, ever.** Not the ROMs, not anything extracted or derived from them (decompiled
   C, listings, graphics, samples, tables copied out of the program; hashes of frames are fine). `rom/`, `src/`,
   `build/`, `assets/`, `*.dat`, `*.lst`, `*.regions` are git-ignored. `symbols.txt` holds addresses and names
   only. Before committing, check that nothing derived from the ROM is staged.
2. **MAME is the reference.** The hardware's behaviour comes from MAME 0.289's `src/mame/dataeast/rohga.cpp` and
   its devices (`deco146.cpp`, `deco16ic.cpp`, `shared/decospr.cpp`, `decocrpt.cpp`, the 68000 and HuC6280 cores,
   `okim6295`, ymfm's YM2151). When the code and MAME disagree, MAME wins in MAME mode. Cite the MAME source a
   behaviour comes from in the comment.
3. **Verify, then claim.** A change to the translator, the runtime or the board model is checked against the
   reference (frame hashes, `tests/`) before it is called done. Report failures as they are.
4. **Licences.** MAME's and ymfm's code is BSD-3-Clause: it may be vendored into `tools/reference/mame` (the
   verification tools) with its copyright headers kept. The game's runtime is this project's own code, written after
   MAME's drivers (credited in each file's header). Other projects' research (FPGA cores, GPL code) is used for
   facts only, never copied.
5. **Two accuracy modes, always switchable** (`docs/accuracy.md` once board mode differs): *MAME mode* is MAME
   0.289's board exactly and must keep matching MAME; *board mode* is what the real PCB does and MAME does not.
   MAME's Nitro Ball is known imperfect (`MACHINE_IMPERFECT_GRAPHICS`: the sprites' priorities are a hand-made
   guess, the priority PROM `jn-00` unused, the sprite buffering possibly one frame short). Board mode fixes come
   from evidence (the PROM's contents, recordings of the real board, published research), each one listed with its
   source. Differences live in the board model behind its accuracy setting, never in the translated program.
6. **`tools/core` is a submodule** (arcade-decomp, CapsLock4284's `timing-model` branch, the one with the 68000's
   lift, timing, translation and decompiler, as DonPachi Recomp's). Do not edit it in place; what this game needs
   that the core lacks (the HuC6280 frontend) lives in this repository (`tools/h6280/`) until it is worth
   contributing upstream.

## The board, in one paragraph

MC68000 at 14 MHz, IRQ 6 at each VBLANK (asserted until a write to 320004); 1 MB of program ROM, 48 KB of work RAM
(FEC000-FF3FFF, FF8000-FFFFFF); a DECO 146 at FF4000 (protection and I/O: inputs, DIPs and the sound latch behind
scrambled addresses); two DECO16IC tilemap chips (pf1 8×8 text, pf2 16×16; pf3+pf4 combined as one 8 bpp layer;
rowscroll), two sprite chips with their own RAM and DMA (chip 2 alpha-blended at 50%), 2048 colours RGB 888 made
visible by a palette DMA, a priority register at 320000. Graphics ROMs encrypted (deco56/deco74). Sound: a HuC6280
with its own 64 KB program, a YM2151 and two OKI M6295s (banked by the YM2151's CT port). Screen 320×240, 58 Hz in
MAME, vertical (ROT270). Details and findings: `docs/hardware.md`.

## Layout

| Path | What |
|---|---|
| `tools/gunball_rom.py` | the ROM set (files, CRC32, SHA-1, regions, the graphics decrypted); `--extract build/gunball.regions` for the tools; checked against MAME's regions byte for byte |
| `tools/game_profile.py` | what the core's modules ask of the game |
| `tools/core/` | arcade-decomp (submodule): 68000 frontend (disassembler, analysis, lift, timing, translate, decompile), the IR, the decompiler |
| `tools/reference/mame/` | MAME 0.289's vendored sources (BSD-3-Clause, headers kept): never in the game |
| `tools/disassemble.py` | the static analysis (the core's `m68000/analysis.py`): `build/listing/gunball.s`, `report.txt`; `--trace FILE` checks it against executed addresses |
| `runtime/` | the board model in C: `board.c` (the bus, memories, DMAs, IRQ 6, the VBLANK's times as MAME's), `deco146.c` and `deco146_table.c` (the DECO 146; the table written by `tools/make_deco146_table.py` from MAME's) |
| `tools/reference/gref.cpp` | the reference: the original program on MAME's 68000 core (`tools/core/konami/reference/mame/m68000`) against `runtime/`; `stub/emu.h` this project's copy of the core's stand-in for MAME's framework, with MAME's access delays (the autovectors' E clock) |
| `tools/mame/trace.lua`, `tools/mame_trace.py` | MAME itself traced (state hash, PC, IRQs, sound latch) and compared with gref frame by frame |
| `tests/controls/` | input scripts ("FRAME PORT VALUE"), `make_*.py` write them |
| `docs/hardware.md` | the board as MAME describes it and what the program and the ROM set were found to do |

(More rows as the milestones of `TODO.md` add them, following Makaimura Recomp's layout: `tools/h6280/`,
`tools/check_translation.py`, `ports/headless/`, `ports/sdl2/`.)

## Working

- The ROM set goes in `rom/`: `gunball.zip` (the clone's 6 program files) and `nitrobal.zip` (the parent's: the
  sound program, graphics, samples, PROM). `python tools/gunball_rom.py` lists what is there; `python
  tools/gunball_rom.py --extract build/gunball.regions` writes the regions the tools read.
- MAME 0.289 (the official Windows build, outside the repository) is at `D:/repositories/mame0289/mame.exe` (or the
  `MAME` environment variable): `mame gunball -rompath rom`. It verifies the set as good.
- Build and check: `python tools/gunball_rom.py --extract build/gunball.regions`, `cmake -S . -B build/msvc && cmake
  --build build/msvc --config Release`, then `python tools/mame_trace.py --frames N [--inputs FILE]` (gref against
  MAME) after any change to the board model. `--dumps FROM:COUNT` keeps a range of frames' states (192 KB a frame:
  the disk is not large, keep ranges short).
- Input scripts are "FRAME PORT VALUE" (PORT: INPUTS, SYSTEM, DSW, DSW3; the value as the board reads it, active
  low), applied at that frame's VBLANK; a negative frame is a setting from power-on (the DIPs); "FRAME mADDR VALUE"
  writes a work RAM byte (gref only: a test's cheat).
- Python 3.10+, run tools from the repository root. Python that reads untrusted downloads runs with `-I`.
- C: CMake 3.20+ and MSVC (Visual Studio 2022 Build Tools are installed) or gcc/clang. C11 for the runtime, C++20
  only in the reference tools (MAME's cores).
- Check windows without disturbing whoever uses the computer: hidden windows, `--shot`, no desktop captures.
- Documentation, comments and commit messages are in English (as the sibling projects). The project owner talks in
  Spanish: answer them in Spanish.
- Comments say what the code does and why, and where a fact comes from (MAME's file, an address in the program, a
  check that proved it). Keep `docs/hardware.md` and `symbols.txt` up to date as things are found.
- Tick `TODO.md` as milestones are reached; add what is found to do. Commit in small, checked steps.

## Commits

Small, one subject each, message in the style of the sibling projects (a sentence saying what changed). End with the
attribution line the session gives. Never commit `rom/`, `build/`, `src/` or anything from the ROM.
