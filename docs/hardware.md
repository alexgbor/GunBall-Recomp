# The board, and what the program does with it

From MAME 0.289's `src/mame/dataeast/rohga.cpp` (BSD-3-Clause, Bryan McPhail) and its devices (`deco146.cpp`,
`deco16ic.cpp`, `shared/decospr.cpp`, `decocrpt.cpp`, `cpu/h6280`, `sound/okim6295.cpp`, `video/bufsprite.h`)
unless an entry says it was found in the program or on the ROM set.

Gun Ball is MAME's `gunball`: the Japanese version of **Nitro Ball** (`nitrobal`, Data East 1992), the same board
(**DE-0358-3**, Data East's "DECO-16" family with Rohga, Wizard Fire, Mutant Fighter...) with its own program
ROMs (`jc00`-`jc05-3`). MAME flags it `MACHINE_IMPERFECT_GRAPHICS`: "blending, priority function wrong".

## Clocks and screen

| | |
|---|---|
| Crystals | 28 MHz, 32.22 MHz |
| Main CPU | MC68000 (Data East custom 59), 14 MHz (28/2). IRQ 6 at each VBLANK, asserted until acknowledged (`irq6_line_assert`; the ack: a write to 320004) |
| Sound CPU | HuC6280 (Hudson), MAME's clock 2.685 MHz (32.22/4/3: "8.050 MHz is XIN on pin 10", verified on the PCB per MAME); IRQ1 (input 0, vector `FFF8`) from the DECO 146's sound latch, IRQ2 (input 1, vector `FFF6`) from the YM2151. Its internal PSG is not connected |
| Sound chips | YM2151 at 3.58 MHz (32.22/9, stereo routed `0.36` L / `0.36` R), its CT port banking the OKIs; OKI M6295 #1 at 1.006875 MHz (32.22/32, pin 7 high `/132` -> 7627 Hz, `0.46` L+R), #2 at 2.01375 MHz (32.22/16, pin 7 high `/132` -> 15255 Hz, `0.18` L+R) |
| Screen | MAME: 58 Hz (a frame 17241379310344827 attoseconds, 1e18/58 rounded down: about 241379.3 68000 cycles, MAME's scheduler running the 68000 to floor(k × frame / cycle) for the k-th VBLANK), VBLANK 529 µs, 320×256 with 320×240 visible (lines 8-247). No raw timing (`set_refresh_hz`): the board's real dot clock and totals are unknown. Rotated 270° (vertical monitor) |

## Main CPU map (`nitrobal_map`)

| Address | |
|---|---|
| 000000-1FFFFF | program ROM (1 MB used: 000000-0FFFFF; d7/b7 sockets empty) |
| 200000-200FFF (mirror 201000) | tilegen 1 (DECO16IC #1) playfield 1 RAM |
| 202000-2027FF (mirror 2028xx) | tilegen 1 playfield 2 RAM |
| 204000-2047FF | playfield 1 rowscroll |
| 206000-2067FF | playfield 2 rowscroll |
| 208000-2087FF (mirror) | tilegen 2 playfield 3 RAM |
| 20A000-20A7FF (mirror) | tilegen 2 playfield 4 RAM |
| 20C000-20C7FF | playfield 3 rowscroll |
| 20E000-20E7FF | playfield 4 rowscroll |
| 300000-30000F | tilegen 1 control (`control_w`) |
| 310000-31000F | tilegen 2 control |
| 320000 | read: DSW3 (player 3's controls); write: priority (`priority_w`: MAME knows 0x00 and 0x20) |
| 320002 | write: ? (ignored) |
| 320004 | write: VBLANK IRQ ack ("sets CA→FFFF→80 at start, then 7, 6 twice at a coin": not understood) |
| 340000-3407FF | sprite RAM 1 (sprite chip 1) |
| 350000 | write: sprite DMA 1 (copies sprite RAM 1 into its buffer) |
| 360000-3607FF | sprite RAM 2 (sprite chip 2, the alpha-blended one) |
| 370000 | write: sprite DMA 2 |
| 380000-381FFF | palette RAM: 2048 colours, two words each (`buffered_palette_w`: marks the colour dirty) |
| 390008 | write: palette DMA (the dirty colours made visible) |
| FEC000-FF3FFF | work RAM |
| FF4000-FF7FFF | DECO 146 (protection and I/O), its addresses scrambled (`ioprot_r/w`'s bitswap) |
| FF8000-FFFFFF | work RAM (the stack: SSP = FFC000 at reset, found in the program's vectors) |

Program vectors (found in the ROM): SSP 00FFC000, reset PC 077C90; IRQ 6 (VBLANK) 00015A, the other autovectors
000108, the traps 000100.

Found in the program: the boot (077C90) also writes FE0400 (0x000D), 390000 (2) and 320002 (3), places MAME's map
leaves unmapped or ignores; it sets both tilegens' 8 control registers, then clears the work RAM (FEC000-FF3FFF,
FF8000-FFFFFF) and the playfields.

Found in the program (M2 verification against gref):
- **Attract demo stack unwind (067BA2-067BAA)**: `000992` resets `A7 = $0.w` (`00FFC000`) and calls `067A8C` at
  `0009B8` (pushing `0009BE` at `00FFBFFC`). At the end of the attract demo, `067BA2` executes `move.l $0.w, D0;
  subq.l #4, D0; movea.l D0, A7; rts`, dropping the inner call frames and returning directly to `0009BE`.
- **Original collision-map bug (00793A / 007E98)**: at stage start `00793A` initializes the collision-map ring offset
  `$fec540` to `0xF800`. The collision lookup `007E98` computes `lea $ffc000.l, A1; adda.w $fec540.l, A1`, which
  sign-extends `0xF800` to `-0x0800` (`A1 = 0xFFB800`). When an object moves into the top 64 pixels of the stage
  before the screen has scrolled (`D1 < 0x40`, offset `< 0x0800`), `007F76` reads `0xFFB800-0xFFBFFF`, which overlaps
  the 68000's stack (`00FFBFxx`): on a 68000 (MAME/gref) leftover return addresses on the stack act as phantom solid
  tiles (observed in `walk_fire` frame 1853 at `00FFBF84` = `0xB162` and `two_players` frame 1902), whereas in the
  decompiled C (which keeps its stack natively) `0xFFB800-0xFFBFFF` remains `0x0000`.

## Timing as MAME has it (checked: gref against MAME, `TODO.md` M1)

- The first VBLANK is at 1/58 s (the screen's VBLANK starts at time 0 with the reset, then each frame period).
- The VBLANK bit (SYSTEM bit 3, through the 146) is set from each VBLANK's start for 529 µs: a 68000 cycle n reads
  it set while n × 71428571428 attoseconds is before the VBLANK's end.
- IRQ 6's autovector acknowledge waits for the 68000's E clock (MAME's default map: `vpa_sync`, a 10-cycle E period,
  then one cycle more): gref takes every IRQ at MAME's cycle only with it.
- A port's change from MAME's input system reaches the board at MAME's next frame update.

## The DECO 146 (`deco146.cpp`)

Data East's protection and I/O chip: 0x4000 bytes of window holding its own RAM, ports read through it with their
address lines scrambled, values shifted, XORed and swapped by tables, the inputs ("INPUTS" P1/P2, "SYSTEM" coins,
service, VBLANK; "DSW" the two DIP banks), and the sound latch to the HuC6280 (an IRQ on its input 0). Nitro Ball's
interface: `set_interface_scramble_reverse`, `set_use_magic_read_address_xor(true)`. The CPU's address goes through
`bitswap<32>(addr, ..., 13,12,11, 17,16,15,14, 10..0) & 0x7FFF` before the chip sees it.

## Sound CPU map (`sound_map`)

| Address (21-bit, through the HuC6280's MPRs) | |
|---|---|
| 000000-00FFFF | jl08.r20 (64 KB) |
| 100000-100001 | nothing |
| 110000-110001 | YM2151 |
| 120000-120001 | OKI #1 |
| 130000-130001 | OKI #2 |
| 140000 | the DECO 146's sound latch (read; clears its IRQ) |
| 1F0000-1F1FFF | RAM (8 KB) |

YM2151 CT port: bit 0 the bank of OKI #1's samples, bit 1 OKI #2's (each 512 KB = two banks of 256 KB).

Found in `jl08.r20` and M4 verification against MAME 0.289:
- **Vectors** (bank 0 at reset, MPR0–7 = 0): `RESET = E000` (immediately executes `SEI; CLD; CSH` -> high-speed
  1 clock/cycle mode, maps MPRs, clears 8 KB RAM with `TAI`), `TIMER = E0E8`, `IRQ1` (DECO 146 soundlatch) `= E204`,
  `IRQ2` (YM2151 Timer B) `= E171`.
- **Stream rates in MAME 0.289**: the exact clock ratio `YM2151 / HuC6280 = 4/3` makes 1 YM2151 sample = 64 YM clocks
  = 48 HuC6280 clocks (`55,937.5 Hz`), while MAME's `ymfm_device_base` allocates its `sound_stream` at integer
  `sample_rate(3580000) = 3580000 / 64 = 55,937 Hz`. Matching MAME's integer stream rate (`55,937 Hz`) for
  `ym.total_clocks` (which drives YM2151 Timer B's `-(total_clocks & 15)` prescaler phase) and independent `7627 Hz`
  / `15255 Hz` streams for OKI #1 and #2 yields 0 differing cycles across all HuC6280 RAM hashes, YM2151 writes, and
  OKI writes in attract (2000 frames), `walk_fire` (4500 frames), and `two_players` (4500 frames).

## Graphics ROMs

Encrypted (`init_nitrobal`): "chars" and "tiles1" by the deco56 table, "tiles2" by deco74 (`decocrpt.cpp`: blocks
of 0x800 words, address scramble, XOR mask, bit swap). `tools/gunball_rom.py` decrypts them; checked against MAME's
regions in memory: all ten regions the same byte for byte.

| Region | Size | |
|---|---|---|
| chars | 128 KB | 8×8 tiles of both tilegens (jl06, jl07) |
| tiles1 | 1 MB | 16×16 tiles of tilegen 1 (mav00, mav01) |
| tiles2 | 2 MB | 16×16 tiles of tilegen 2 (mav02, mav03) |
| sprites1 | 3 MB | sprite chip 1 (mav04-07) |
| sprites2 | 512 KB | sprite chip 2 (mav08, mav09) |
| oki1, oki2 | 512 KB each | ADPCM samples (mav10, mav11) |
| proms | 1 KB | jn-00.17l, "Priority (unused)" by MAME |

## Video (`screen_update_nitrobal`)

- **Tilegen 1** (DECO 55/56 family, `deco16ic`): pf1 64×32 tiles (8×8, the text and HUD), pf2 32×32 (16×16).
  **Tilegen 2**: pf3 and pf4 32×32, drawn **combined as one 8 bpp layer** (`tilemap_12_combine_draw`), colour bank
  and mask 0. Bank callback: `(bank & 0x30) << 8`. Rowscroll per playfield. Flip: tilegen 1's control bit 7.
- **Two sprite chips** (`decospr`, the "alt format"), each with its own RAM and DMA: chip 1's colours at
  0x400-0x5FF of the palette, chip 2's at 0x600-0x6FF; chip 2's pixel bit 0x100 means **alpha-blended at 50%**.
- **Palette**: 2048 colours, RGB 888 (word 0 low byte blue, word 1 high green, low red), made visible only by the
  palette DMA at 390008.
- **Order (MAME's guess)**: fill with pen 512; pf3+pf4 opaque; pf2 with a priority 0x008 (priority 0x00) or 0x040
  (0x20); then `mixnitroballlayer`: each sprite pixel's priority by its bits 9-11 and the priority register, from
  a hand-made table ("TODO: verify this from real PCB"); chip 2 over chip 1 by a fixed priority, alpha where bit
  8; last pf1 on top.
- **Sprite lag**: MAME's comment for Rohga: "spriteram seems to be triple buffered (no sprite lag on real PCB, but
  there is on driver with only double buffering)".
- **M3 verification notes (checked pixel-for-pixel against MAME 0.289)**:
  - Sprite blink bit (`w0 & 0x2000`, `decospr.cpp` line 401) tests `screen().frame_number() & 1`; in MAME
    `screen_update_nitrobal` runs in `vblank_begin` *before* `vblank_end` increments `m_frame_number`, so frame `k`
    (0-based, matching `trace.lua`'s previous-frame `screen:pixels()`) renders with `frame_number == k`.
  - Under Flip Screen (`pf12_control[0] & 0x80`), MAME's `tilemap_t::pixmap()` is pre-flipped (`TILEMAP_FLIPX |
    TILEMAP_FLIPY`), so `deco16ic::tilemap_12_combine_draw` (`custom_tilemap_draw`) reads `(511 - src_x, 511 - sy)`
    from the combined pf3+pf4 maps even though `custom_tilemap_draw` does not negate scroll registers.
  - Across attract (6000 frames), `walk_fire`, `two_players`, and Flip Screen DIP ON (`7FBF`), full-frame rendering at
    VBLANK matches MAME 0.289 with 0 differing pixels (no mid-frame `control_w` raster splits hit in these runs).

### The priority PROM (`jn-00.17l`, decoded)

`jn-00.17l` (MB7116, 1024 × 4-bit) is the real hardware mixing PROM that MAME loads and does not use. Its 10-bit
address encodes `A9 = (gb.priority >> 5) & 1`, `A8 = alpha enable`, `A7 = alpha target (0 = SPR2, 1 = PF3)`,
`A6 = /PF2_opaque`, `A5 = /PF3_opaque`, `A4 = /SPR2_opaque`, `A3 = /SPR1_opaque`, `A2:A1 = (pix1 >> 9) & 3`
(SPR1 2-bit priority `0..3`), `A0 = (pix1 >> 8) & 1` (SPR1 bank `4` vs `5`). Its 4-bit output selects palette
bank `D2..D0` (`1=PF2, 2=PF3+4, 3=PF4, 4/5=SPR1, 6=SPR2`) with `D3` enabling 50% alpha blending of `SPR2` (or `PF3`
when `A7=1`). Full derivation, MAME differences, and verification results are documented in
[docs/accuracy.md](accuracy.md) and checked by `tools/check_prom.py`.

### Sprite buffering vs VBLANK (found in the program)

In `func_00015A` (VBLANK IRQ 6), the 68000 triggers `0x350000` (Sprite DMA 1), `0x370000` (Sprite DMA 2), and
`0x390008` (Palette DMA) and then immediately commits all four playfield scroll registers (`func_0004F4`) within
the same VBLANK interrupt. Thus sprites and tilemaps scan out together on the following active frame with 0 frames
of relative lag (see [docs/accuracy.md](accuracy.md)).

## Inputs (`INPUT_PORTS_START( nitrobal )`)

- INPUTS (through the 146): P1 bits 0-7 up, down, left, right, button 1, button 2, -, start 1; P2 the same in
  bits 8-15. All active low.
- SYSTEM: coin 1, coin 2, service, VBLANK (active high).
- DSW: SW1 coin A (1-3), coin B (4-6), flip screen (7), "2 credits to start, 1 to continue" (8); SW2 lives 1-4
  (1,2), difficulty (3,4), split coin chutes (5), players 2 or 3 (6), "shot button to start" (7), demo sounds (8,
  MAME's default on).
- DSW3 at 320000 (not a DIP bank): player 3's up, down, left, right, button 1, button 2, -, coin 3. Player 3 has no
  start in MAME's ports.
