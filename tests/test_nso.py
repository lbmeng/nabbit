"""All input images in these tests are constructed from scratch."""

import hashlib
import json
from pathlib import Path
import random
import struct
import subprocess
import sys
import tempfile
import unittest

from nabbit_tools.nso import FormatError, inspect_npdm, lz4_block, parse_nso


def fixture(compressed=False):
    header = bytearray(0x100)
    header[:4] = b"NSO0"
    struct.pack_into("<I", header, 0xC, 0x3F if compressed else 0x38)
    struct.pack_into("<I", header, 0x3C, 8)
    header[0x40:0x60] = bytes(range(32))
    payload = bytearray()
    for i, data in enumerate((b"\x1e\xff\x2f\xe1", b"SYNTHETIC", b"\0\0\0\0")):
        encoded = bytes([len(data) << 4]) + data if compressed else data
        struct.pack_into("<III", header, 0x10 + i * 16, 0x100 + len(payload), i * 0x1000, len(data))
        struct.pack_into("<I", header, 0x60 + i * 4, len(encoded))
        header[0xA0 + i * 32 : 0xC0 + i * 32] = hashlib.sha256(data).digest()
        payload.extend(encoded)
    return header + payload


class NsoTests(unittest.TestCase):
    def test_plain_and_compressed_segments(self):
        plain, compressed = parse_nso(fixture()), parse_nso(fixture(True))
        self.assertEqual([s.data for s in plain.segments], [s.data for s in compressed.segments])
        self.assertEqual(plain.bss_size, 8)
        self.assertEqual(plain.build_id, bytes(range(32)).hex())
        self.assertFalse(plain.report()["execution_supported"])

    def test_header_does_not_claim_architecture(self):
        self.assertIn("not encoded", parse_nso(fixture()).report()["architecture"])

    def test_hash_mismatch(self):
        raw = fixture()
        raw[-1] ^= 1
        with self.assertRaisesRegex(FormatError, "SHA-256"):
            parse_nso(raw)

    def test_truncated_and_wrong_magic(self):
        for data in (b"", b"NSO0", b"X" * 0x100, fixture()[:-1]):
            with self.subTest(length=len(data)), self.assertRaises(FormatError):
                parse_nso(data)

    def test_version_and_flags(self):
        for offset, value in ((4, 1), (0xC, 1 << 6)):
            raw = fixture()
            struct.pack_into("<I", raw, offset, value)
            with self.assertRaisesRegex(FormatError, "version or flags"):
                parse_nso(raw)

    def test_allocation_and_address_bounds(self):
        with self.assertRaisesRegex(FormatError, "limit"):
            parse_nso(fixture(), limit=4)
        raw = fixture()
        struct.pack_into("<I", raw, 0x34, 0xFFFFFFFC)
        with self.assertRaisesRegex(FormatError, "address space"):
            parse_nso(raw)

    def test_memory_overlap(self):
        raw = fixture()
        struct.pack_into("<I", raw, 0x24, 2)
        with self.assertRaisesRegex(FormatError, "overlap"):
            parse_nso(raw)

    def test_file_overlap(self):
        raw = fixture()
        struct.pack_into("<I", raw, 0xC, 0)
        struct.pack_into("<I", raw, 0x20, 0x100)
        with self.assertRaisesRegex(FormatError, "overlap"):
            parse_nso(raw)

    def test_segment_cannot_include_header(self):
        raw = fixture()
        struct.pack_into("<I", raw, 0x10, 0x80)
        with self.assertRaisesRegex(FormatError, "outside"):
            parse_nso(raw)

    def test_lz4_overlapping_match(self):
        self.assertEqual(lz4_block(b"\x32abc\x03\x00\x50defgh", 14), b"abcabcabcdefgh")

    def test_lz4_invalid_streams(self):
        for data, size in (
            (b"\xf0", 20),
            (b"\x10", 1),
            (b"\0\0\0", 4),
            (b"\0\x01\0", 4),
            (b"\x10a\x01", 5),
            (b"\x10a\x01\0", 4),
            (b"\x10a", 2),
        ):
            with self.subTest(data=data), self.assertRaises(FormatError):
                lz4_block(data, size)

    def test_npdm_flags(self):
        raw = bytearray(0x80)
        raw[:4] = b"META"
        raw[0xC] = 4
        self.assertEqual(inspect_npdm(raw)["architecture"], "aarch32")
        self.assertEqual(inspect_npdm(raw)["address_space_type"], 2)
        raw[0xC] |= 1
        self.assertEqual(inspect_npdm(raw)["architecture"], "aarch64")
        with self.assertRaises(FormatError):
            inspect_npdm(raw[:10])

    def test_mutated_headers_are_bounded(self):
        rng = random.Random(0x4E534F)
        for _ in range(200):
            raw = fixture(True)
            for _ in range(3):
                raw[rng.randrange(len(raw))] = rng.randrange(256)
            try:
                parse_nso(raw, limit=4096)
            except FormatError:
                pass

    def test_cli_reports_only_metadata(self):
        script = Path(__file__).resolve().parents[1] / "tools" / "survey.py"
        with tempfile.TemporaryDirectory() as folder:
            source = Path(folder) / "synthetic-module"
            source.write_bytes(fixture())
            result = subprocess.run(
                [sys.executable, "-B", str(script), str(source)],
                capture_output=True,
                text=True,
                check=True,
            )
            report = json.loads(result.stdout)
            self.assertEqual(report["game_support"], "unverified")
            self.assertNotIn("SYNTHETIC", result.stdout)
            source.write_bytes(b"bad")
            result = subprocess.run(
                [sys.executable, "-B", str(script), str(source)], capture_output=True, text=True
            )
            self.assertEqual(result.returncode, 1)
            self.assertIn("header", result.stderr)


if __name__ == "__main__":
    unittest.main()
