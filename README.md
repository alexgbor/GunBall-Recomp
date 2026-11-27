# Gun Ball Recomp

A native PC port of Data East's 1992 arcade game **Gun Ball** (the Japanese version of *Nitro Ball*), in the making.
It is being made the way [Makaimura Recomp](https://github.com/alexgbor/Makaimura-Recomp) and
[DonPachi Recomp](https://github.com/CapsLock4284/DonPachi-Recomp) were: the arcade board's 68000 program translated
ahead of time into C (then decompiled into readable C) and run on a model of the board, checked frame by frame
against MAME, with the tools of [arcade-decomp](https://github.com/cheviman/arcade-decomp)
([CapsLock4284's fork](https://github.com/CapsLock4284/arcade-decomp/tree/timing-model), which has the 68000's
translator, timing and decompiler).

**Status: the start.** The board is identified and described ([docs/hardware.md](docs/hardware.md)): Data East's
DE-0358-3, a 68000 with a DECO 146 protection chip, two DECO16IC tilemap chips, two sprite chips (one
alpha-blended), and a HuC6280 sound CPU with a YM2151 and two OKI M6295s. The ROM set is read and its graphics
decrypted the same as MAME. The board's model in C (`runtime/`) runs the original 68000 program on MAME's 68000
core (`gref`) the same as MAME 0.289 itself, at every frame checked: the memory, the CPU's place, every interrupt
and every sound command, to the cycle. The plan is in [TODO.md](TODO.md).

MAME's emulation of this game is marked imperfect (its sprites' priorities are a guess, the board's priority PROM is
not used). The port will match MAME first, and then aim at the real board's picture as a second, switchable mode,
from the evidence there is (the PROM's contents, recordings of the board).

## The ROM set

**This repository contains no game data.** You need your own copy of MAME's ROM sets: `gunball.zip` and its parent
`nitrobal.zip`, in `rom/`.

```sh
git clone --recursive <this repository>
python tools/gunball_rom.py                                   # what of the set is found in rom/
python tools/gunball_rom.py --extract build/gunball.regions   # its regions, the graphics decrypted, for the tools
cmake -S . -B build/msvc && cmake --build build/msvc --config Release   # the board model, gref, the oracles
python tools/disassemble.py                                   # the static analysis: build/listing/gunball.s
python tools/mame_trace.py --frames 2000                      # gref against MAME 0.289 (MAME env. variable)
```

## License

BSD 3-Clause (`LICENSE`). The game is not included and not covered by it.

## Credits

- **Gun Ball** / **Nitro Ball** is © 1992 Data East Corporation. This is an unofficial fan project, not connected
  with or endorsed by the rights holders.
- The hardware model follows [MAME](https://github.com/mamedev/mame)'s `dataeast/rohga.cpp` (Bryan McPhail) and its
  devices (`deco146.cpp`, `deco16ic.cpp`, `decospr.cpp`, `decocrpt.cpp`: Nicola Salmoria, David Haywood and the MAME
  team; BSD-3-Clause).
- The decompiler core is [arcade-decomp](https://github.com/cheviman/arcade-decomp) (in `tools/core`), from
  [CapsLock4284's fork](https://github.com/CapsLock4284/arcade-decomp/tree/timing-model).
