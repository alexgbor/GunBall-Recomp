# Gun Ball Recomp

A native PC port of Data East's 1992 arcade game **Gun Ball** (the Japanese version of *Nitro Ball*), built in the
same style as [Makaimura Recomp](https://github.com/alexgbor/Makaimura-Recomp) and
[DonPachi Recomp](https://github.com/CapsLock4284/DonPachi-Recomp): both arcade CPUs — the main 68000 program and
the HuC6280 sound program — are translated ahead of time into native C and run on a cycle-accurate model of the
DE-0358-3 board, verified frame for frame, pixel for pixel, and sample for sample against MAME 0.289. Zero CPU
interpreters, not an emulator, not a remake.

## Features

- **Verified 1:1 fidelity against MAME 0.289:** 68000 main CPU, DECO 146 protection & I/O, dual DECO16IC tilemaps
  (`pf1` 8x8, `pf2` 16x16, `pf3+pf4` 8 bpp combined, rowscroll), dual sprite chips (50% alpha blending on chip 2),
  2048-colour palette DMA, and the complete HuC6280 + YM2151 + dual banked OKI M6295 sound board (0 diffs across
  attract, 1P, and 2P traces; 0.995+ stereo WAV correlation against MAME).
- **Native SDL2 window:** vertical 240 x 320 (ROT270) presentation, 3:4 monitor or square pixels, sharp/smooth
  scaling, and TATE vertical CRT presets (`SCANLINES`, `ARCADE`, `PVM`).
- **Side HUD panels:** rendered in Gun Ball's own 8x8 ROM font with live P1/P2/P3 status, hi-score, credits,
  speedrun timer, input display, slowdown meter, hotkeys, and contextual menu help.
- **3-player support & arcade DIPs:** keyboard + 3 gamepads, all 10 board DIP switches, `gunball.ini`.
- **Save states, practice, replays, high scores:** 8 deterministic save-state slots (`F5`/`F6`/`F7`), Practice
  Stage Select for all 5 stages (custom lives and balls), frame-exact replay capture/playback, and persistent high
  scores (`gunball.hi`).
- **Video recording (`F12`):** 1080p/1440p H.264 + stereo AAC MP4 of the full window view (via Windows Media
  Foundation or ffmpeg), or lossless `BOARD AVI`.
- **ROM drag-and-drop & self-updater:** first-run ROM drop screen (`gunball.zip` + `nitrobal.zip`, CRC-32 verified,
  built-in DECO 56 / DECO 74 decryption) and GitHub Releases auto-updater.

## The ROM set

**This repository contains no game data.** You need your own copy of MAME's ROM sets: `gunball.zip` and its parent
`nitrobal.zip`. Place them in `rom/` (when building from source) or drag them onto the game window on first run.

## Building from source

Prerequisites: Python 3.10+, CMake 3.20+, MSVC (Visual Studio 2022) or GCC/Clang, and SDL2 (on Windows, unpack
`SDL2-devel-2.x.x-VC` into `build/downloads/sdl2/`).

```sh
git clone --recursive https://github.com/alexgbor/GunBall-Recomp.git
cd GunBall-Recomp

# 1. Verify and extract the ROM regions from rom/ (git-ignored)
python tools/gunball_rom.py --extract build/gunball.regions

# 2. Decompile the 68000 program into src/ (git-ignored)
python tools/decompile.py

# 3. Configure and build (gunball, gb_headless, and reference verification tools)
cmake -S . -B build/msvc
cmake --build build/msvc --config Release
```

The playable binary is built to `build/bin/gunball.exe` (with `SDL2.dll` copied alongside it).

## Verification

With MAME 0.289 available (set `MAME=path/to/mame.exe`):

```sh
python tools/mame_trace.py --frames 2000                     # gref vs MAME 0.289 (CPU, IRQs, sound latch)
python tools/check_translation.py --frames 2000              # decompiled C vs gref
python tools/check_video.py --frames 2000                    # video pixels vs MAME 0.289
python tools/check_sound.py --frames 2000                    # HuC6280 + YM2151 + OKI M6295 vs MAME 0.289
python tools/check_states.py                                 # deterministic save state round-trip
```

To package Windows (`release/GunBall-<version>-win64.zip`) or Linux (`release/GunBall-<version>-linux-x86_64.tar.gz`,
via Docker) release archives, strictly allow-listed with zero ROM data:

```powershell
powershell -ExecutionPolicy Bypass -File tools\make_release.ps1
powershell -ExecutionPolicy Bypass -File tools\make_release.ps1 -Linux
```

## Documentation

- [docs/hardware.md](docs/hardware.md) — board hardware reference and findings
- [docs/accuracy.md](docs/accuracy.md) — MAME 1:1 vs Board mode (`jn-00.17l` priority PROM decoding & sprite sync)
- [TODO.md](TODO.md) — milestone checklist and roadmap
- [CHANGELOG.md](CHANGELOG.md) — player-facing release notes

## License

BSD 3-Clause (`LICENSE`). The game is not included and not covered by it.

## Credits

- **Gun Ball** / **Nitro Ball** is © 1992 Data East Corporation. This is an unofficial fan project, not connected
  with or endorsed by the rights holders.
- The hardware model follows [MAME](https://github.com/mamedev/mame)'s `dataeast/rohga.cpp` (Bryan McPhail) and its
  devices (`deco146.cpp`, `deco16ic.cpp`, `decospr.cpp`, `decocrpt.cpp`, `h6280`, `okim6295`: Nicola Salmoria,
  David Haywood, Bryan McPhail and the MAME team; BSD-3-Clause), and Aaron Giles's [ymfm](https://github.com/aaronsgiles/ymfm)
  for the YM2151 (BSD-3-Clause).
- The decompiler core is [arcade-decomp](https://github.com/cheviman/arcade-decomp) (in `tools/core`), from
  [CapsLock4284's fork](https://github.com/CapsLock4284/arcade-decomp/tree/timing-model).
