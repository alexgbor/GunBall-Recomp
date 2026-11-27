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


if __name__ == "__main__":
    for name, make in (("three_players", three_players), ("dips_flip_shot", dips_flip_shot)):
        (HERE / f"{name}.txt").write_text("\n".join(make()) + "\n", encoding="utf-8", newline="\n")
        print(f"Wrote tests/controls/{name}.txt")
