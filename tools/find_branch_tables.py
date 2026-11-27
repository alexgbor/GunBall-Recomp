"""
Name:        find_branch_tables.py
Description: finds the tables of BRA the program calls or jumps into through a register ("lea (TABLE,PC), An" then
             "jsr/jmp (An,Dn.w)") that the core's analysis does not follow, and prints their entries as symbols.txt's
             code lines
Version:     0.1.0
Created:     28-11-2026

license:BSD-3-Clause
Usage: python tools/find_branch_tables.py    (after python tools/disassemble.py: reads build/listing/gunball.s)
A table's slots are tools/branch_tables.py's (slots()). The lines it prints are addresses and
names only; the ones symbols.txt already has are left out.
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path[:0] = [str(ROOT / "tools" / "core"), str(ROOT / "tools")]
import branch_tables  # noqa: E402
import gunball_rom  # noqa: E402

SITE = re.compile(r"^    ([0-9A-F]{6})  j(?:sr|mp)\s+\((A\d),D\d\.w\)")
LEA = re.compile(r"lea\s+\(\$([0-9a-f]+),PC\), (A\d)")
LINE = re.compile(r"^    ([0-9A-F]{6})  (.*)")


def main():
    image = gunball_rom.build_program(gunball_rom.load_set(ROOT / "rom"))
    listing = (ROOT / "build" / "listing" / "gunball.s").read_text().splitlines()
    known = set()
    for line in (ROOT / "symbols.txt").read_text(encoding="utf-8").splitlines():
        parts = line.split("#", 1)[0].split()
        if len(parts) >= 3 and parts[1] in ("code", "func"):
            known.add(int(parts[0], 16))
    tables = {}
    for number, line in enumerate(listing):
        site = SITE.match(line)
        if not site:
            continue
        for back in range(number - 1, max(number - 8, 0), -1):
            lea = LEA.search(listing[back])
            if lea and lea.group(2) == site.group(2):
                tables.setdefault(int(lea.group(1), 16), set()).add(int(site.group(1), 16))
                break
    for base in sorted(tables):
        entries = branch_tables.slots(image, base)
        new = [entry for entry in entries if entry not in known]
        if not new:
            continue
        sites = " ".join(f"{site:06X}" for site in sorted(tables[base]))
        print(f"# {base:06X}: {len(entries)} slots, from {sites}")
        for entry in new:
            print(f"{entry:06X} code branch_{base:06X}_{(entry - base) // 4:02d}")


if __name__ == "__main__":
    main()
