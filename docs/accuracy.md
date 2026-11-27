# Accuracy Modes: MAME 1:1 vs Board Mode

Gun Ball Recomp provides two switchable hardware accuracy modes (`gb_accuracy_mode` in
`runtime/include/gunball/video.h`, switchable in the in-game menu under **ACCURACY**, via `accuracy` in
`gunball.ini`, or via `--accuracy mame|board` on the command line):

- **MAME 1:1 (`GB_ACCURACY_MAME`)**: reproduces MAME 0.289's `src/mame/dataeast/rohga.cpp` (`screen_update_nitrobal`
  and `mixnitroballlayer`) exactly, pixel for pixel and sample for sample. Used for all reference checks against
  MAME 0.289.
- **Board (`GB_ACCURACY_BOARD`)**: models what the physical Data East **DE-0358-3** PCB does where MAME 0.289 uses
  an approximation or leaves a hardware component unused. Every difference is backed by evidence from the dumped
  ROMs or the 68000 program itself and lives strictly inside the board model (`runtime/`), never in the decompiled
  68000 program (`src/`).

---

## 1. Priority PROM `jn-00.17l` (implemented in Board mode)

### Background

MAME 0.289 flags `nitrobal` / `gunball` with `MACHINE_IMPERFECT_GRAPHICS` (`"nitrobal : blending, priority function
wrong"`) and loads the 1 KB Fujitsu MB7116 bipolar PROM **`jn-00.17l`** (at board position `17L`, CRC-32 `6ac77b84`,
1024 × 4-bit) into the `proms` region without ever reading it. Instead, `rohga.cpp`'s `mixnitroballlayer` uses two
hand-crafted 8-entry priority lookup tables (`PRI1_MODE_00` and `PRI1_MODE_20`) indexed by `(pix1 >> 9) & 7` and
fixed priorities for `PF2` (`0x08` / `0x40`) and `SPR2` (`0x80` / `0x10`).

### Decoded Pinout of `jn-00.17l`

Exhaustive truth-table analysis of all 1024 entries of `jn-00.17l` (verified by `tools/check_prom.py`) uniquely
determines all 10 address lines `A9..A0` and all 4 output lines `D3..D0`:

| Pin | Signal | Meaning |
|---|---|---|
| `A9` | `(gb.priority >> 5) & 1` | Priority register `0x320000` bit 5: `0` = `SPR2` over `PF2`; `1` = `PF2` over `SPR2` |
| `A8` | Alpha enable | `1` when the alpha source (`SPR2` bit 8 `pix2 & 0x100` when `A7=0`, or `PF3` when `A7=1`) enables 50% blending |
| `A7` | Alpha target select | `0` = `SPR2` alpha (used by Gun Ball / Nitro Ball); `1` = `PF3` alpha (inherited from shared DE-0358-3 PCB / *Wizard Fire*, unused in Nitro Ball's combined 8 bpp `PF3+PF4` mode) |
| `A6` | `/PF2_opaque` | `0` if `PF2` pixel pen ≠ 0, `1` if transparent |
| `A5` | `/PF3_opaque` | `0` if `PF3` (combined `PF3+PF4` 8 bpp layer on bank 2) is opaque, `1` if transparent |
| `A4` | `/SPR2_opaque` | `0` if `SPR2` pixel pen ≠ 0, `1` if transparent |
| `A3` | `/SPR1_opaque` | `0` if `SPR1` pixel pen ≠ 0, `1` if transparent |
| `A2:A1` | `(pix1 >> 9) & 3` | `SPR1` 2-bit priority (`w2` bits 6..5): `00` = above all 4 layers, `01` = below top 1, `10` = below top 2, `11` = below top 3 |
| `A0` | `(pix1 >> 8) & 1` | `SPR1` palette bank bit (`w2` bit 4): `0` → bank 4 (`0x400..0x4FF`), `1` → bank 5 (`0x500..0x5FF`) |

The 4-bit output `D3..D0` directly selects the palette bank / video source and alpha blending:

- **`D2..D0`** (`sel & 7`):
  - `1` → `PF2` (palette bank 1, `0x100..0x1FF`)
  - `2` → `PF3` / combined `PF3+PF4` (palette bank 2, `0x200..0x2FF`)
  - `3` → `PF4` fallback (palette bank 3, `0x300..0x3FF`; unused in Nitro Ball, where palette bank 3 is all zero and `PF3+PF4` is combined 8 bpp on bank 2 with `A5 = 0`)
  - `4` → `SPR1` low bank (`0x400..0x4FF`, when `A0 = 0`)
  - `5` → `SPR1` high bank (`0x500..0x5FF`, when `A0 = 1`)
  - `6` → `SPR2` solid (`0x600..0x6FF`)
  - (`0` = `PF1`, palette bank `0x000..0x0FF`, never appears in `jn-00.17l` because `PF1` is always muxed on top of the PROM output.)
- **`D3`** (`sel & 8`): when set (`9 = 1|8`, `a = 2|8`, `b = 3|8`, `c = 4|8`, `d = 5|8`), blend the alpha layer (`SPR2` at 50% when `A7 = 0`) over the base source chosen by `D2..D0`. Output `0xE` (`6|8`) never occurs because `SPR2` cannot alpha-blend onto itself.

This analytical priority-stack model matches **1022 of 1024** bytes of `jn-00.17l` identically. The only 2 differing
entries (`0x166` → `4` instead of `c`, `0x167` → `5` instead of `d`: `A9=0, A8=1, A7=0, PF2/PF3` transparent,
`SPR2/SPR1` opaque, `SPR1 pri = 3`) are reproduced verbatim because `mix_board_prom()` in `runtime/src/video.c`
indexes `v->proms[]` directly.

### Exact Differences vs MAME 0.289 (`mixnitroballlayer`)

1. **`gb.priority == 0x00` (`A9 = 0`)**: For all sprite priorities `0, 1, 2, 4, 5, 6` (`w2` bits 7..5), `jn-00.17l`
   matches MAME's `PRI1_MODE_00` identically (including `SPR2` 50% alpha blending over `SPR1 pri = 1/5`, `PF2`, and
   `PF3+PF4`). For `SPR1 pri = 3/7` (`A2:A1 = 11`), `jn-00.17l` places `SPR1` behind `PF3+PF4` (`A5 = 0` → `2`),
   whereas MAME leaves `PF3+PF4` untagged in `priority_bitmap` so `SPR1 pri = 3/7` draws in front of `PF3+PF4`.
2. **`gb.priority == 0x20` (`A9 = 1`)**: Gun Ball's 68000 program only ever writes `0x00` or `0x20` to `0x320000`
   (17 writes found in `src/`: `0x20` in `init_bonus_area_aliens` [`0093A2`], `init_stage_aliens_world` [`009D2A`,
   Stage 4 *Aliens World*], and `game_14.c:3034`). Because
   `w2` bit 7 (`pix1[11]`) is not connected to `jn-00.17l`, `SPR1 pri = 1` (`001`) and `SPR1 pri = 5` (`101`) have
   identical priority (`A2:A1 = 01`: below `PF2`, **above `SPR2`**). MAME's hand-made `PRI1_MODE_20` placed `pri = 1`
   at `0x004` (below `SPR2`'s `0x010`) and `pri = 7` (`111`) at `0x200` (above `PF2`), whereas `jn-00.17l` places
   `pri = 1` above `SPR2` and `pri = 7` at the bottom (`A2:A1 = 11`).
3. **Empirical cross-check**: Across 3,650 consecutive attract frames (`0..3649`, covering the title screen shadow,
   Ghost Town translucent ghosts, and Aliens World translucent green glass floor with `0x320000 = 0x20`), 450
   sampled `walk_fire` frames (`0..4490`), 667 sampled frames across 20,000 attract frames, and 765 sampled frames
   across `all_stages.txt` (Stages 1–5 + Bonus Slot + Bonus Arenas), Board mode
   (`mix_board_prom`) and MAME mode (`mix_sprites_mame`) produce **0 differing pixels**, independently confirming the
   decoded PROM pinout on every exercised scene while using the true hardware PROM table for all priority
   combinations (including later stages and `pri = 1 / 3 / 7` overlaps).

---

## 2. Sprite Buffering Investigation (no divergence from MAME)

MAME's `rohga.cpp` carries a driver-wide comment originally written for *Rohga*: *"spriteram seems to be triple
buffered (no sprite lag on real PCB, but there is on driver with only double buffering)"*.

Inspection of Gun Ball's VBLANK IRQ 6 handler (`func_00015A` in `src/game_00.c`) shows that Gun Ball does **not**
suffer from 1-frame sprite lag under MAME's double-buffered `0x350000` / `0x370000` DMA model:

- During active video, the 68000 computes the next frame's sprite lists into `0x340000` / `0x360000` and stages the
  matching playfield scroll values in work RAM (`unk_FEC5BA`/`unk_FEC5BE`, `unk_FEC004..00E`), setting `unk_FEC002 = 1`
  when complete.
- Inside VBLANK IRQ 6 (`func_00015A`), the 68000 triggers `0x350000` (Sprite DMA 1), `0x370000` (Sprite DMA 2), and
  `0x390008` (Palette DMA) at the top of the handler, and then calls `func_0004F4` in the **same** VBLANK IRQ 6 to
  commit all four playfield scroll registers (`0x300002..08`, `0x310002..08`).
- Consequently, on the following active frame, both the newly DMA'd sprite buffers and the newly committed tilemap
  scroll registers scan out together with 0 frames of relative sprite lag. No triple-buffering hack is needed or
  applied in Board mode.

---

## 3. Open Items Requiring Physical PCB Evidence

The following hardware questions remain identical to MAME 0.289 until physical PCB measurements or recordings of a
real Gun Ball / Nitro Ball board provide direct evidence:

- **Exact screen refresh rate and raw CRTC totals**: MAME uses `58 Hz` (`set_refresh_hz(58)`, 529 µs VBLANK) with no
  measured dot clock or H/V totals.
- **Real PCB footage of later stages / bosses**: comparing stages 2–5 and boss encounters where `0x320000 = 0x20` or
  `SPR1 pri = 1 / 3 / 7` overlap `SPR2` against PCB recordings to verify whether any additional hardware nuances
  (e.g., `SPR2` upper attribute bits or palette fade timing) exist.
