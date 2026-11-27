"""
Name:        make_coverage.py
Description: writes additional coverage input scripts: three_players.txt (3P cabinet DIP 5FFF, Coin 1/2 + Service
             Coin, all 3 players starting with Shot and playing simultaneously on INPUTS + DSW3) and
             dips_flip_shot.txt (Flip Screen ON, 2 Credits to Start, Split Coin Chutes ON, Hardest, 4 Lives,
             Shot to Start)
Version:     0.1.0
Created:     27-11-2026

license:BSD-3-Clause
"""
import random
from pathlib import Path

HERE = Path(__file__).resolve().parent
UP, DOWN, LEFT, RIGHT, B1, B2 = 0x01, 0x02, 0x04, 0x08, 0x10, 0x20
DIRECTIONS = [0, UP, DOWN, LEFT, RIGHT, UP | LEFT, UP | RIGHT, DOWN | LEFT, DOWN | RIGHT]


def play_3p(lines, start, end, seed):
    rng = random.Random(seed)
    frame = start
    while frame < end:
        in_val = 0xFFFF
        for player in range(2):
            pressed = rng.choice(DIRECTIONS) | (B1 if rng.random() < 0.45 else 0) | (B2 if rng.random() < 0.15 else 0)
            in_val &= ~(pressed << (8 * player))
        p3 = rng.choice(DIRECTIONS) | (B1 if rng.random() < 0.45 else 0) | (B2 if rng.random() < 0.15 else 0)
        dsw3_val = 0xFFFF & ~p3
        lines.append(f"{frame} INPUTS {in_val:04X}")
        lines.append(f"{frame} DSW3 {dsw3_val:04X}")
        frame += rng.randint(5, 28)
    lines.append(f"{end} INPUTS FFFF")
    lines.append(f"{end} DSW3 FFFF")


def three_players():
    # DSW 5FFF: 3 Players (bit 13 = 0), default 1C/1CR, Normal, 3 Lives, Demo Sounds ON
    lines = [
        "# 3-player cabinet (DSW 5FFF): Coin 1, Coin 2, Service Coin, all 3 players start with Shot and play",
        "-1 DSW 5FFF",
        "900 SYSTEM 0006", "906 SYSTEM 0007",   # Coin 1
        "920 SYSTEM 0005", "926 SYSTEM 0007",   # Coin 2
        "940 SYSTEM 0003", "946 SYSTEM 0007",   # Service Coin (bit 2)
        "1000 INPUTS EFEF", "1000 DSW3 FFEF",   # P1, P2, P3 Shot to start
        "1008 INPUTS FFFF", "1008 DSW3 FFFF",
    ]
    play_3p(lines, 1100, 4500, seed=3)
    return lines


def dips_flip_shot():
    # DSW 223F: Flip Screen ON (bit 6=0), 2 Credits to Start ON (bit 7=0), 4 Lives (bits 9..8=10),
    # Hardest (bits 11..10=00), Split Coin Chutes ON (bit 12=0), 2 Players (bit 13=1), Shot to Start ON (bit 14=0),
    # Demo Sounds OFF (bit 15=1? bit 15=0 is Demo Sounds ON -> 0x223F: bit 15=0, bit 14=0, bit 13=1, bit 12=0,
    # bits 11..10=00, bits 9..8=10, bit 7=0, bit 6=0, bits 5..0=111111 = 0x223F)
    lines = [
        "# DIP coverage (DSW 223F): Flip Screen ON, 2 Credits to Start, 4 Lives, Hardest, Split Chutes, Shot to Start",
        "-1 DSW 223F",
        "900 SYSTEM 0006", "906 SYSTEM 0007",   # Coin 1 (chute 1)
        "920 SYSTEM 0006", "926 SYSTEM 0007",   # Coin 1 again (2 credits to start)
        "940 SYSTEM 0005", "946 SYSTEM 0007",   # Coin 2 (chute 2)
        "960 SYSTEM 0005", "966 SYSTEM 0007",   # Coin 2 again
        "1000 INPUTS EFEF", "1008 INPUTS FFFF", # P1 & P2 Shot to start
    ]
    rng = random.Random(4)
    frame = 1100
    while frame < 4500:
        in_val = 0xFFFF
        for player in range(2):
            pressed = rng.choice(DIRECTIONS) | (B1 if rng.random() < 0.4 else 0) | (B2 if rng.random() < 0.15 else 0)
            in_val &= ~(pressed << (8 * player))
        lines.append(f"{frame} INPUTS {in_val:04X}")
        frame += rng.randint(5, 28)
    lines.append("4500 INPUTS FFFF")
    return lines


def all_stages():
    # Exercises all 5 stages (Combat Field, Strange Football, Ghost Town, Aliens World, Space Station),
    # all 5 Bonus Arenas (009192..0095CA, including Aliens Bonus Arena 0093A2 with video_priority_reg=0x20),
    # the Stage Clear slot/bonus screen (04AFE0), the Ending sequence (00A340), and Name Entry (075F7E),
    # using gref/gb_headless RAM pokes (mFEC55E/F stage_clear_flag, mFEC576/7 bonus_stage_earned,
    # mFEC57A/B bonus_stage_timer, mFF2803 P1 lives).
    lines = [
        "# Multi-stage coverage (gref & gb_headless): Stages 1..5, all 5 Bonus Arenas, Bonus Slot, Ending, Name Entry",
        "900 SYSTEM 0006", "906 SYSTEM 0007",       # Coin 1
        "1000 INPUTS FF7F", "1008 INPUTS FFFF",     # Start 1 -> Stage 1 (Combat Field)
        "1120 mFF2803 09",                          # Keep 9 lives so P1 stays alive across stages
    ]

    def segment(start, end, seed):
        rng = random.Random(seed)
        f = start
        while f < end:
            pressed = rng.choice(DIRECTIONS) | (B1 if rng.random() < 0.5 else 0) | (B2 if rng.random() < 0.15 else 0)
            lines.append(f"{f} INPUTS {0xFFFF & ~pressed:04X}")
            f += rng.randint(6, 24)
        lines.append(f"{end} INPUTS FFFF")

    # Each stage cycle (~3250f): 350f gameplay -> trigger stage_clear + bonus_stage_earned ->
    # Bonus Slot (04AFE0) + Bonus Arena (008E9A / 009180) -> next stage.
    # Stage 5 clear runs Space Bonus Arena -> final Bonus Slot -> Ending (00A340) -> Name Entry (075F7E).
    stage_starts = [1150, 4400, 7650, 10900, 14150]
    for idx, st in enumerate(stage_starts, 1):
        clear_f = st + 350
        segment(st, clear_f - 10, seed=10 * idx + 1)
        lines += [
            f"{clear_f} mFEC55E FF", f"{clear_f} mFEC55F FF",
            f"{clear_f} mFEC576 7F", f"{clear_f} mFEC577 FF",
            f"{clear_f} mFF2803 09",
        ]
        # Play through Bonus Slot + Bonus Arena (also keep P1 alive with 9 lives)
        segment(clear_f + 260, st + 3150, seed=10 * idx + 2)
        lines += [f"{clear_f + 1600} mFF2803 09"]

    # Play through Stage 5 final Bonus Slot + Ending Sequence (00A340) + Name Entry (075F7E)
    segment(17400, 19800, seed=99)
    return lines


if __name__ == "__main__":
    for name, make in (
        ("three_players", three_players),
        ("dips_flip_shot", dips_flip_shot),
        ("all_stages", all_stages),
    ):
        (HERE / f"{name}.txt").write_text("\n".join(make()) + "\n", encoding="utf-8", newline="\n")
        print(f"Wrote tests/controls/{name}.txt")
