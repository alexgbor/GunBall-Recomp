"""
Name:        make_basic.py
Description: writes the first input scripts: walk_fire.txt (a coin, a one-player game: moving in the 8 directions,
             both buttons, pseudo-random play) and two_players.txt (two coins, both players)
Version:     0.1.0
Created:     27-11-2026

license:BSD-3-Clause
Script format (gref --inputs, tools/mame/trace.lua): "FRAME PORT VALUE", the port's value as the board reads it from
the VBLANK after FRAME on (active low). INPUTS: P1 bits 0-7 (up, down, left, right, button 1, button 2, -, start 1),
P2 bits 8-15. SYSTEM: coin 1, coin 2, service.
"""
import random
from pathlib import Path

HERE = Path(__file__).resolve().parent
UP, DOWN, LEFT, RIGHT, B1, B2, START = 0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x80


def play(lines, start, end, seed, players=1):
    rng = random.Random(seed)
    frame = start
    directions = [0, UP, DOWN, LEFT, RIGHT, UP | LEFT, UP | RIGHT, DOWN | LEFT, DOWN | RIGHT]
    while frame < end:
        value = 0xFFFF
        for player in range(players):
            pressed = rng.choice(directions) | (B1 if rng.random() < 0.4 else 0) | (B2 if rng.random() < 0.15 else 0)
            value &= ~(pressed << (8 * player))
        lines.append(f"{frame} INPUTS {value & 0xFFFF:04X}")
        frame += rng.randint(4, 30)
    lines.append(f"{end} INPUTS FFFF")


def walk_fire():
    lines = ["# a coin, start 1, pseudo-random play (tests/controls/make_basic.py)",
             "900 SYSTEM 0006", "906 SYSTEM 0007", "1000 INPUTS FF7F", "1006 INPUTS FFFF"]
    play(lines, 1100, 9000, 1)
    return lines


def two_players():
    lines = ["# two coins, start 2, both players (tests/controls/make_basic.py)",
             "900 SYSTEM 0006", "906 SYSTEM 0007", "920 SYSTEM 0006", "926 SYSTEM 0007",
             "1000 INPUTS 7FFF", "1006 INPUTS FFFF"]
    play(lines, 1100, 9000, 2, players=2)
    return lines


if __name__ == "__main__":
    for name, make in (("walk_fire", walk_fire), ("two_players", two_players)):
        (HERE / f"{name}.txt").write_text("\n".join(make()) + "\n", encoding="utf-8", newline="\n")
