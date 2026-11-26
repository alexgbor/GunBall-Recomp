"""
Name:        gunball_rom.py
Description: the ROM set of Gun Ball (Data East, 1992; MAME's gunball, the Japanese clone of nitrobal): its files,
             its regions as MAME loads them (the graphics decrypted), and the 68000 program built from them
Version:     0.1.0
Created:     27-11-2026

license:BSD-3-Clause
After MAME 0.289's src/mame/dataeast/rohga.cpp (BSD-3-Clause, Bryan McPhail): ROM_START( gunball ), whose files not
its own come from its parent, ROM_START( nitrobal ), and init_nitrobal, which decrypts the graphics: deco56 for
"chars" and "tiles1", deco74 for "tiles2" (src/mame/dataeast/decocrpt.cpp, Nicola Salmoria, vendored in
tools/reference/mame/: its tables are read from there, not copied). MAME's sets are split: gunball.zip holds the six
program files of its own, nitrobal.zip the rest. A merged set (nitrobal.zip with the clones' files in it) and a
folder of files work as well: files are known by their CRC32 and size and checked by their SHA-1.

The 68000's program (14 MHz) is 1 MB at 000000-0FFFFF, big-endian, each pair of files interleaved (the .d files the
even bytes, the .b files the odd); 100000-1FFFFF are two empty sockets (d7, b7), which MAME leaves 0.
"""
import hashlib
import os
import re
import zipfile
import zlib
from dataclasses import dataclass

SET = "gunball"
PARENT = "nitrobal"
TITLE = "Gun Ball (Japan)"


@dataclass(frozen=True)
class RomFile:
    name: str
    size: int
    crc: int
    sha1: str
    region: str      # maincpu, audiocpu, chars, tiles1, tiles2, sprites1, sprites2, oki1, oki2, proms
    offset: int      # where in its region
    step: int = 1    # 2: ROM_LOAD16_BYTE (every other byte from 'offset')


# ROM_START( gunball ): the order is MAME's
FILES = (
    RomFile("jc01.3d", 0x20000, 0x61BFA998, "bee57cf5f1759d68948d27a2aaa817c4fc1e5e5a", "maincpu", 0x000000, 2),
    RomFile("jc00.3b", 0x20000, 0x73BA8F74, "7bb27e6f81c6ff79fe391faf6e05114a6cd85a5b", "maincpu", 0x000001, 2),
    RomFile("jc03.5d", 0x20000, 0x19231612, "fc9e4a2fd09d4a27631260261bb138bc134e0882", "maincpu", 0x040000, 2),
    RomFile("jc02.5b", 0x20000, 0xA254F34C, "25ff595eccd6fc2734fefdcda5d35c65112506c4", "maincpu", 0x040001, 2),
    RomFile("jc05-3.6d", 0x40000, 0xF750A709, "d339bbac2be95e2947f1195816e4d147e1d38a8f", "maincpu", 0x080000, 2),
    RomFile("jc04-3.6b", 0x40000, 0xAD711767, "b5df0fa521ff08ddf5b6203b73a7cb8c6d3121b8", "maincpu", 0x080001, 2),
    RomFile("jl08.r20", 0x10000, 0x93D93FE1, "efc618724251d23a23b3019d475f7739a7e88751", "audiocpu", 0x00000),
    RomFile("jl06.d10", 0x10000, 0x91CF668E, "fc153eaa09777f79369037a139470ad1118e8d7e", "chars", 0x00000, 2),
    RomFile("jl07.d12", 0x10000, 0xE61D0E42, "80d6ada356c721b0be826554ec6731dbbc19e0ab", "chars", 0x00001, 2),
    RomFile("mav00.b10", 0x80000, 0x34785D97, "094f881cd699d1b9fd079778f20f8c9d83283e6e", "tiles1", 0x00000),
    RomFile("mav01.b12", 0x80000, 0x8B531B16, "f734286f4510b2c09dc2d6d2b8c8da9dc4424287", "tiles1", 0x80000),
    RomFile("mav02.b16", 0x100000, 0x20723BF7, "b3491d98ff415701fec2b58d85f99c743d71b013", "tiles2", 0x000000),
    RomFile("mav03.e16", 0x100000, 0xEF6195F0, "491bc030519c78b84396f7f8a21df9daf8acc140", "tiles2", 0x100000),
    RomFile("mav04.b19", 0x100000, 0x8BA48385, "926ae1e0e99b8e022b6798ceb29dd080cfc1bada", "sprites1", 0x000000),
    RomFile("mav05.e19", 0x100000, 0xD92D769C, "8012e7f2b9a7cbccde8da90025647443beb6c47c", "sprites1", 0x180000),
    RomFile("mav06.b20", 0x80000, 0xAE6201A5, "c0ae87fa96d12377c5522cb8adfed03373ab3757", "sprites1", 0x100000),
    RomFile("mav07.e20", 0x80000, 0x5FC10CCD, "7debcf223802d5c2ea3d29d39850c8756c863b31", "sprites1", 0x280000),
    RomFile("mav08.b23", 0x40000, 0x64966576, "40c14c0f62eef0317abfb7192505e0337fb5cde5", "sprites2", 0x00000),
    RomFile("mav09.e23", 0x40000, 0x1CE7B51A, "17ed8f34bf6d057e0504e72e95f448d5923aa82e", "sprites2", 0x40000),
    RomFile("mav10.r17", 0x80000, 0x8AD734B0, "768b9f54bbf4b54591cafecb7a27960da919ce84", "oki1", 0x00000),
    RomFile("mav11.r19", 0x80000, 0xEF513908, "72db6c704071d7a784b3768c256fc51087e9e93c", "oki2", 0x00000),
    RomFile("jn-00.17l", 0x400, 0x6AC77B84, "9e1e2cabdb20b819e592a0f07d15658062227fa4", "proms", 0x000),
)

REGIONS = {"maincpu": 0x200000, "audiocpu": 0x10000, "chars": 0x20000, "tiles1": 0x100000, "tiles2": 0x200000,
           "sprites1": 0x300000, "sprites2": 0x80000, "oki1": 0x80000, "oki2": 0x80000, "proms": 0x400}

PROGRAM_FILES = tuple(f.name for f in FILES if f.region == "maincpu")
PROGRAM_SIZE = 0x100000    # the six files; the region's second MB is the empty sockets

# init_nitrobal: which regions are decrypted, by which table
DECRYPT = {"chars": "deco56", "tiles1": "deco56", "tiles2": "deco74"}

HERE = os.path.dirname(os.path.abspath(__file__))
DECOCRPT = os.path.join(HERE, "reference", "mame", "decocrpt.cpp")


class MissingFiles(Exception):
    def __init__(self, missing):
        self.missing = missing
        super().__init__("missing from the ROM set: " + ", ".join(f.name for f in missing))


def _candidates(path):
    """Every file found at 'path' (a .zip, or a folder of files and .zips), as (name, data)."""
    if os.path.isdir(path):
        for entry in sorted(os.listdir(path)):
            full = os.path.join(path, entry)
            if entry.lower().endswith(".zip"):
                yield from _candidates(full)
            elif os.path.isfile(full) and os.path.getsize(full) <= 0x100000:
                with open(full, "rb") as handle:
                    yield entry, handle.read()
        return
    with zipfile.ZipFile(path) as archive:
        for info in archive.infolist():
            if not info.is_dir() and info.file_size <= 0x100000:
                yield info.filename, archive.read(info)


def find_files(paths, needed=FILES):
    """The set's files from 'paths' (zips or folders), by CRC32 and size; each checked by its SHA-1."""
    wanted = {(f.crc, f.size): f for f in needed}
    found = {}
    for path in paths:
        if not os.path.exists(path):
            continue
        for name, data in _candidates(path):
            rom = wanted.get((zlib.crc32(data) & 0xFFFFFFFF, len(data)))
            if rom and rom.name not in found and hashlib.sha1(data).hexdigest() == rom.sha1:
                found[rom.name] = data
    return found, [f for f in needed if f.name not in found]


def default_paths(root):
    """Where the set is looked for: rom/ (gunball.zip and nitrobal.zip, or loose files)."""
    rom = os.path.join(root, "rom")
    return [os.path.join(rom, f"{SET}.zip"), os.path.join(rom, f"{PARENT}.zip"), rom]


# --- the graphics' encryption (decocrpt.cpp) -----------------------------------------------------------------------

def _decocrpt_tables():
    """decocrpt.cpp's tables, read from the vendored file: {name: [numbers]}."""
    with open(DECOCRPT, encoding="utf-8") as handle:
        text = handle.read()
    tables = {}
    for match in re.finditer(r"static const uint\d+_t (\w+)\[[^=]*=\s*\{(.*?)\n\};", text, re.S):
        tables[match.group(1)] = [int(n, 0) for n in re.findall(r"0x[0-9a-fA-F]+|\d+", match.group(2))]
    return tables


def decrypt_gfx(data, kind):
    """deco_decrypt (decocrpt.cpp): blocks of 0x800 big-endian words, each word taken from a scrambled place in its
    block, XORed with one of 16 masks and its bits swapped by one of 8 patterns. 'kind' is "deco56" or "deco74"."""
    t = _decocrpt_tables()
    masks, patterns = t["xor_masks"], t["swap_patterns"]
    xor_table, address_table, swap_table = t[kind + "_xor_table"], t[kind + "_address_table"], t[kind + "_swap_table"]
    assert len(masks) == 16 and len(patterns) == 128 and len(address_table) == 0x800
    words = [data[i] << 8 | data[i + 1] for i in range(0, len(data), 2)]
    # bitswap<16>(v, p[0]..p[15]): the result's bit 15 is v's bit p[0], ... its bit 0 is v's bit p[15]
    out = bytearray(len(data))
    for i in range(len(words)):
        address = (i & ~0x7FF) | address_table[i & 0x7FF]
        pattern = patterns[swap_table[i & 0x7FF] * 16:swap_table[i & 0x7FF] * 16 + 16]
        value = words[address] ^ masks[xor_table[address & 0x7FF]]
        result = 0
        for bit in range(16):
            result |= ((value >> pattern[bit]) & 1) << (15 - bit)
        out[2 * i], out[2 * i + 1] = result >> 8, result & 0xFF
    return bytes(out)


def load_regions(paths, needed=FILES, decrypt=True):
    """The regions as MAME has them after init_nitrobal (the graphics decrypted unless 'decrypt' is false)."""
    found, missing = find_files(paths, needed)
    if missing:
        raise MissingFiles(missing)
    regions = {}
    for rom in needed:
        region = regions.setdefault(rom.region, bytearray(REGIONS[rom.region]))
        region[rom.offset:rom.offset + rom.size * rom.step:rom.step] = found[rom.name]
    if decrypt:
        for name, kind in DECRYPT.items():
            if name in regions:
                regions[name] = decrypt_gfx(regions[name], kind)
    return {name: bytes(data) for name, data in regions.items()}


def load_program(paths):
    """The 68000's program, 1 MB from address 0."""
    needed = tuple(f for f in FILES if f.region == "maincpu")
    return load_regions(paths, needed)["maincpu"][:PROGRAM_SIZE]


# --- what the core (tools/core, through tools/game_profile.py) asks of the ROM set's module -------------------------

PROGRAM_AREAS = [(0x000000, PROGRAM_SIZE)]


def canonical_address(address):
    """The program's place for a 68000 address, or None outside the ROM (no mirrors)."""
    return address if 0 <= address < PROGRAM_SIZE else None


def load_set(source):
    """The set's files from a folder (rom/: gunball.zip, nitrobal.zip or loose files) or a .zip: {name: bytes}."""
    source = str(source)
    paths = default_paths(os.path.dirname(source)) if os.path.basename(source) == "rom" else [source]
    found, missing = find_files(paths + [source])
    if any(f.name in PROGRAM_FILES for f in missing):
        raise MissingFiles([f for f in missing if f.name in PROGRAM_FILES])
    return found


def _region(files, name):
    region = bytearray(REGIONS[name])
    for rom in FILES:
        if rom.region == name:
            region[rom.offset:rom.offset + rom.size * rom.step:rom.step] = files[rom.name]
    return bytes(region)


def build_program(files):
    """The 68000's program, 1 MB from address 0, from load_set's files."""
    return _region(files, "maincpu")[:PROGRAM_SIZE]


def build_sound(files):
    """The HuC6280's program, 64 KB (its 21-bit address 000000-00FFFF)."""
    return _region(files, "audiocpu")


class ProgramMemory:
    """Reads of the program ROM by 68000 address, big-endian."""
    def __init__(self, image):
        self.image = image

    def read8(self, address):
        return self.image[address]

    def read16(self, address):
        return self.image[address] << 8 | self.image[address + 1]

    def read32(self, address):
        return self.read16(address) << 16 | self.read16(address + 2)


def write_regions(path, regions):
    """The regions as the reference and the headless tools read them (build/gunball.regions, never committed):
    "GBRG", then each region's name (16 bytes, NUL padded), size (4 bytes, little endian) and bytes."""
    with open(path, "wb") as out:
        out.write(b"GBRG")
        for name, data in regions.items():
            out.write(name.encode().ljust(16, bytes(1)))
            out.write(len(data).to_bytes(4, "little"))
            out.write(data)


def read_regions(path):
    with open(path, "rb") as handle:
        data = handle.read()
    assert data[:4] == b"GBRG", path
    regions, at = {}, 4
    while at < len(data):
        name = data[at:at + 16].rstrip(bytes(1)).decode()
        size = int.from_bytes(data[at + 16:at + 20], "little")
        regions[name] = data[at + 20:at + 20 + size]
        at += 20 + size
    return regions


if __name__ == "__main__":
    import sys
    root = os.path.dirname(HERE)
    if len(sys.argv) > 2 and sys.argv[1] == "--extract":
        paths = sys.argv[3:] or default_paths(root)
        found, missing = find_files(paths)
        have = {f.region for f in FILES} - {f.region for f in missing}
        regions = load_regions(paths, tuple(f for f in FILES if f.region in have))
        write_regions(sys.argv[2], regions)
        print(f"{sys.argv[2]}: " + ", ".join(regions) + (f" (missing: {', '.join(sorted({f.region for f in missing}))})"
                                                        if missing else ""))
        sys.exit(0)
    paths = sys.argv[1:] or default_paths(root)
    found, missing = find_files(paths)
    for rom in FILES:
        print(f"  {'ok     ' if rom.name in found else 'MISSING'}  {rom.name:10s} {rom.region:9s} {rom.crc:08x}")
    print(f"{len(found)} of {len(FILES)} files" + (" (the program's are all there)" if all(
        n in found for n in PROGRAM_FILES) else ""))
    sys.exit(1 if missing else 0)
