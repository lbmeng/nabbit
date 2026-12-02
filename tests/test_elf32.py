"""Exercise dynamic metadata with original, synthetic AArch32 modules."""

from dataclasses import replace
import json
from pathlib import Path
import random
import struct
import subprocess
import sys
import tempfile
import unittest

from nabbit_tools.elf32 import Image, inspect_aarch32
from nabbit_tools.nso import FormatError, Nso, Segment


def fixture():
    text, rodata, data = bytearray(0x100), bytearray(0x400), bytearray(0x200)
    struct.pack_into("<II", text, 0, 0xEA000016, 0x20)
    struct.pack_into(
        "<4s6i",
        text,
        0x20,
        b"MOD0",
        0x3000 - 0x20,
        0x3200 - 0x20,
        0x3300 - 0x20,
        0x2100 - 0x20,
        0x2118 - 0x20,
        0x3240 - 0x20,
    )
    struct.pack_into("<II", text, 0x60, 0xE12FFF1E, 0xE12FFF1E)
    strings = b"\0sdk\0synthetic\0host_call\0entry\0thumb_entry\0hidden\0weak\0"
    rodata[: len(strings)] = strings
    records = [
        (0, 0, 0, 0, 0, 0),
        (strings.index(b"host_call"), 0, 0, 0x12, 0, 0),
        (strings.index(b"entry"), 0x60, 4, 0x12, 0, 1),
        (strings.index(b"thumb_entry"), 0x81, 2, 0x12, 0, 1),
        (strings.index(b"hidden"), 0x64, 4, 0x12, 2, 1),
        (strings.index(b"weak"), 0, 0, 0x22, 0, 0),
    ]
    for index, record in enumerate(records):
        struct.pack_into("<IIIBBH", rodata, 0x80 + index * 16, *record)
    for index, address in enumerate((0x60, 0x80, 0x100)):
        struct.pack_into(
            "<II", rodata, 0x100 + index * 8, (address - (0x2100 + index * 8)) & 0x7FFFFFFF, 1
        )
    struct.pack_into("<II", rodata, 0x140, 1, len(records))
    struct.pack_into("<II", rodata, 0x180, 0x3100, 23)
    struct.pack_into("<II", rodata, 0x188, 0x3280, (1 << 8) | 21)
    struct.pack_into("<IIi", rodata, 0x1A0, 0x3104, 2, -4)
    struct.pack_into("<II", rodata, 0x1B0, 0x3108, (1 << 8) | 22)
    tags = [
        (1, 1),
        (1, 1),
        (14, strings.index(b"synthetic")),
        (4, 0x2140),
        (5, 0x2000),
        (10, len(strings)),
        (6, 0x2080),
        (11, 16),
        (17, 0x2180),
        (18, 16),
        (19, 8),
        (7, 0x21A0),
        (8, 12),
        (9, 12),
        (23, 0x21B0),
        (2, 8),
        (20, 17),
        (12, 0x60),
        (13, 0x64),
        (25, 0x3120),
        (27, 4),
        (0, 0),
    ]
    for index, pair in enumerate(tags):
        struct.pack_into("<iI", data, index * 8, *pair)
    struct.pack_into("<I", data, 0x120, 0x60)
    return Nso(
        "00" * 32,
        (
            Segment("text", 0, bytes(text), False),
            Segment("rodata", 0x2000, bytes(rodata), False),
            Segment("data", 0x3000, bytes(data), False),
        ),
        0x100,
        "00" * 32,
    )


def write(nso, address, content):
    segments = []
    matched = False
    for segment in nso.segments:
        raw = bytearray(segment.data)
        offset = address - segment.address
        if 0 <= offset and offset + len(content) <= len(raw):
            raw[offset : offset + len(content)] = content
            matched = True
        segments.append(replace(segment, data=bytes(raw)))
    if not matched:
        raise ValueError("test mutation is outside its fixture")
    return replace(nso, segments=tuple(segments))


def word(nso, address, value):
    return write(nso, address, struct.pack("<I", value))


def tag(nso, key, value):
    data = nso.segments[2]
    for offset in range(0, len(data.data), 8):
        current, _ = struct.unpack_from("<iI", data.data, offset)
        if current == key:
            return word(nso, data.address + offset + 4, value)
        if current == 0:
            break
    raise ValueError("test tag not present")


def encode_nso(nso):
    raw = bytearray(0x100)
    raw[:4] = b"NSO0"
    struct.pack_into("<I", raw, 0x3C, nso.bss_size)
    for index, segment in enumerate(nso.segments):
        struct.pack_into(
            "<III", raw, 0x10 + index * 16, len(raw), segment.address, len(segment.data)
        )
        raw.extend(segment.data)
    return raw


class Elf32Tests(unittest.TestCase):
    def test_symbols_relocations_and_function_seeds(self):
        report = inspect_aarch32(fixture())
        self.assertEqual(report["needed"], ["sdk", "sdk"])
        self.assertEqual(report["soname"], "synthetic")
        self.assertEqual(report["symbol_count"], 6)
        self.assertEqual([symbol["name"] for symbol in report["imports"]], ["host_call", "weak"])
        self.assertEqual([symbol["name"] for symbol in report["exports"]], ["entry", "thumb_entry"])
        self.assertEqual(report["function_seeds"], [0x60, 0x64, 0x80, 0x81])
        self.assertEqual(report["thumb_seed_count"], 1)
        self.assertEqual([table["count"] for table in report["relocations"]], [2, 1, 1])
        self.assertEqual(report["relocations"][0]["types"][1]["name"], "R_ARM_RELATIVE")
        self.assertEqual(report["relocations"][0]["referenced_symbols"], [1])
        self.assertEqual(report["unwind"]["entries"], 3)
        self.assertEqual(
            report["initializers"]["arrays"], [{"kind": "init", "address": 0x3120, "count": 1}]
        )
        self.assertFalse(report["execution_supported"])

    def test_sparse_image_and_explicit_bss_reads(self):
        image = Image(fixture())
        self.assertEqual(image.read(0x32FC, 4, zero_bss=True), bytes(4))
        self.assertEqual(image.read(0x31FC, 8, zero_bss=True), bytes(8))
        for address, size in ((0x200, 4), (0x31FC, 8), (0xFFFFFFFF, 2), (-1, 4)):
            with self.subTest(address=address), self.assertRaises(FormatError):
                image.read(address, size)
        with self.assertRaises(FormatError):
            image.read(0x32FC, 8, zero_bss=True)
        sparse = replace(
            fixture(),
            segments=(
                Segment("text", 0, b"zero", False),
                Segment("rodata", 0xFFFF0000, b"high", False),
                Segment("data", 0xFFFF1000, b"data", False),
            ),
        )
        self.assertEqual(Image(sparse).read(0xFFFF0000, 4), b"high")

    def test_adjacent_initialized_segments(self):
        nso = replace(
            fixture(),
            segments=(
                Segment("text", 0, b"abcd", False),
                Segment("rodata", 4, b"efgh", False),
                Segment("data", 8, b"ijkl", False),
            ),
        )
        self.assertEqual(Image(nso).read(2, 8), b"cdefghij")

    def test_mod0_relative_offsets_and_extents(self):
        for address, value in (
            (4, 0x21),
            (4, 0x1000),
            (0x20, 0),
            (0x24, 0x80000000),
            (0x28, 0),
            (0x2C, 0x4000),
            (0x30, 0x20E1),
            (0x34, 0),
        ):
            with self.subTest(address=address, value=value), self.assertRaises(FormatError):
                inspect_aarch32(word(fixture(), address, value))

    def test_negative_mod0_relative_offset(self):
        nso = fixture()
        original = Image(nso).read(0x3000, 22 * 8)
        nso = write(nso, 0x2200, original)
        header = struct.pack(
            "<4s6i", b"MOD0", 0x2200 - 0x3100, 0x100, 0x200, 0x2100 - 0x3100, 0x2118 - 0x3100, 0x140
        )
        nso = word(write(nso, 0x3100, header), 4, 0x3100)
        self.assertEqual(inspect_aarch32(nso)["dynamic_address"], 0x2200)

    def test_duplicate_and_unterminated_dynamic_tags(self):
        nso = word(fixture(), 0x3008, 14)
        with self.assertRaisesRegex(FormatError, "duplicate"):
            inspect_aarch32(nso)
        nso = write(fixture(), 0x3000, struct.pack("<iI", 1, 0) * 64)
        with self.assertRaisesRegex(FormatError, "not backed"):
            inspect_aarch32(nso)

    def test_empty_dynamic_table(self):
        report = inspect_aarch32(word(fixture(), 0x3000, 0))
        self.assertEqual(report["symbol_count"], 0)
        self.assertEqual(report["needed"], [])
        self.assertEqual(report["relocations"], [])

    def test_companion_tags_and_entry_sizes(self):
        for key, value in (
            (11, 24),
            (19, 16),
            (9, 8),
            (20, 6),
            (27, 3),
            (18, 15),
            (8, 11),
            (2, 9),
            (25, 0x1000),
            (12, 0x1000),
        ):
            with self.subTest(key=key, value=value), self.assertRaises(FormatError):
                inspect_aarch32(tag(fixture(), key, value))
        with self.assertRaisesRegex(FormatError, "companion"):
            inspect_aarch32(word(fixture(), 0x3020, 100))

    def test_symbol_and_hash_boundaries(self):
        for address, value in (
            (0x2140, 0),
            (0x2144, 0xFFFFFFFF),
            (0x2148, 6),
            (0x2080, 1),
            (0x2090, 0xFFFFFFFF),
            (0x20A4, 0x1000),
        ):
            with self.subTest(address=address), self.assertRaises(FormatError):
                inspect_aarch32(word(fixture(), address, value))
        for key, value in ((4, 0x23FC), (6, 0x23F0), (5, 0x1000), (10, 0xFFFFFFFF)):
            with self.subTest(key=key), self.assertRaises(FormatError):
                inspect_aarch32(tag(fixture(), key, value))

    def test_unterminated_or_out_of_range_strings(self):
        for nso in (
            write(fixture(), 0x2000, b"x"),
            tag(fixture(), 10, 2),
            tag(fixture(), 1, 0xFFFFFFFF),
        ):
            with self.assertRaises(FormatError):
                inspect_aarch32(nso)

    def test_relocation_references_and_target_bounds(self):
        for address, value in (
            (0x2180, 0x1000),
            (0x2184, (6 << 8) | 21),
            (0x2188, 0x32FE),
            (0x21A0, 0xFFFFFFFE),
        ):
            with self.subTest(address=address), self.assertRaises(FormatError):
                inspect_aarch32(word(fixture(), address, value))

    def test_unknown_relocations_remain_visible(self):
        report = inspect_aarch32(word(fixture(), 0x2184, 254))
        self.assertIn(
            {"type": 254, "name": "unknown", "count": 1}, report["relocations"][0]["types"]
        )

    def test_rela_plt_and_none_relocation(self):
        nso = tag(tag(tag(fixture(), 23, 0x21A0), 2, 12), 20, 7)
        nso = write(nso, 0x2180, struct.pack("<II", 0xFFFFFFFF, 0))
        self.assertEqual(inspect_aarch32(nso)["relocations"][2]["encoding"], "RELA")

    def test_exidx_targets(self):
        for address, value in ((0x2100, 0x80000000), (0x2100, 0)):
            with self.subTest(address=address), self.assertRaises(FormatError):
                inspect_aarch32(word(fixture(), address, value))

    def test_exidx_can_have_separately_ordered_groups(self):
        nso = word(fixture(), 0x2100, (0x80 - 0x2100) & 0x7FFFFFFF)
        nso = word(nso, 0x2108, (0x60 - 0x2108) & 0x7FFFFFFF)
        report = inspect_aarch32(nso)
        self.assertFalse(report["unwind"]["ordered"])
        self.assertIn(0x60, report["function_seeds"])
        self.assertIn(0x80, report["function_seeds"])
        self.assertTrue(inspect_aarch32(fixture())["unwind"]["ordered"])

    def test_mutated_metadata_stays_bounded(self):
        rng = random.Random(0x454C4632)
        original = fixture()
        for _ in range(300):
            segment = rng.choice(original.segments)
            address = segment.address + rng.randrange(len(segment.data))
            nso = write(original, address, bytes([rng.randrange(256)]))
            try:
                inspect_aarch32(nso)
            except FormatError:
                pass

    def test_cli_requires_explicit_aarch32_npdm(self):
        script = Path(__file__).resolve().parents[1] / "tools" / "survey.py"
        with tempfile.TemporaryDirectory() as folder:
            source, npdm = Path(folder) / "module", Path(folder) / "main.npdm"
            source.write_bytes(encode_nso(fixture()))
            command = [sys.executable, "-B", str(script), str(source), "--dynamic"]
            missing = subprocess.run(command, capture_output=True, text=True)
            self.assertEqual(missing.returncode, 1)
            self.assertIn("NPDM", missing.stderr)
            process = bytearray(0x80)
            process[:4] = b"META"
            npdm.write_bytes(process)
            result = subprocess.run(
                command + ["--npdm", str(npdm)], capture_output=True, text=True, check=True
            )
            report = json.loads(result.stdout)
            self.assertEqual(report["modules"][0]["dynamic"]["soname"], "synthetic")
            self.assertEqual(report["game_support"], "unverified")
            process[0xC] = 1
            npdm.write_bytes(process)
            result = subprocess.run(command + ["--npdm", str(npdm)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 1)
            self.assertIn("AArch32", result.stderr)


if __name__ == "__main__":
    unittest.main()
