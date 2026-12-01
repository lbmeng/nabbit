from pathlib import Path
import struct
import tempfile
import unittest

from import_fixtures import gamecard, partition
from nabbit_tools.package import ImportFailure, Package


class PackageTests(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.addCleanup(self.directory.cleanup)
        self.root = Path(self.directory.name)

    def save(self, data, suffix=".nsp"):
        path = self.root / ("input" + suffix)
        path.write_bytes(data)
        return path

    def test_nsp_and_xci_extract_identical_members(self):
        for suffix, encode in ((".nsp", partition), (".xci", gamecard)):
            with (
                self.subTest(suffix=suffix),
                Package(self.save(encode([("test.nca", b"own data")]), suffix)) as package,
            ):
                output = self.root / ("content" + suffix)
                package.copy(package.entries["test.nca"], output)
                self.assertEqual(output.read_bytes(), b"own data")

    def test_truncated_tables_and_ranges(self):
        data = partition([("a.nca", b"data")])
        for end in (0, 15, 30, len(data) - 1):
            with self.subTest(end=end), self.assertRaises(ImportFailure):
                Package(self.save(data[:end]))
        invalid = bytearray(data)
        struct.pack_into("<Q", invalid, 16, (1 << 64) - 1)
        with self.assertRaisesRegex(ImportFailure, "outside"):
            Package(self.save(invalid))

    def test_path_traversal_and_windows_aliases(self):
        for name in ("../a", "/a", "a/b", "a\\b", "C:a", "CON", "a.", "a ", "a:stream", "\x01"):
            with self.subTest(name=name), self.assertRaisesRegex(ImportFailure, "unsafe"):
                Package(self.save(partition([(name, b"data")])))
        with self.assertRaisesRegex(ImportFailure, "duplicate"):
            Package(self.save(partition([("A.nca", b"a"), ("a.nca", b"b")])))

    def test_overlapping_members(self):
        data = bytearray(partition([("a", b"aaaa"), ("b", b"bbbb")]))
        struct.pack_into("<Q", data, 16 + 24, 2)
        with self.assertRaisesRegex(ImportFailure, "overlap"):
            Package(self.save(data))

    def test_metadata_limits_and_invalid_strings(self):
        for offset, value in ((4, 100000), (8, 0xFFFFFFFF), (16 + 16, 0xFFFF)):
            data = bytearray(partition([("a", b"data")]))
            struct.pack_into("<I", data, offset, value)
            with self.subTest(offset=offset), self.assertRaises(ImportFailure):
                Package(self.save(data))

    def test_xci_root_and_member_hashes(self):
        data = bytearray(gamecard([("a.nca", b"data")]))
        with Package(self.save(data, ".xci")) as package:
            offset = package.entries["a.nca"].offset
        data[offset] ^= 1
        with self.assertRaisesRegex(ImportFailure, "hash"):
            Package(self.save(data, ".xci"))
        data = bytearray(gamecard([("a.nca", b"data")]))
        data[0x140] ^= 1
        with self.assertRaisesRegex(ImportFailure, "hash"):
            Package(self.save(data, ".xci"))

    def test_xci_valid_data_extent_is_checked(self):
        for value in (0, 0xFFFFFFFF):
            data = bytearray(gamecard([("a.nca", b"data")]))
            struct.pack_into("<I", data, 0x118, value)
            with self.subTest(value=value), self.assertRaisesRegex(ImportFailure, "valid-data"):
                Package(self.save(data, ".xci"))

    def test_wrong_container_kind(self):
        with self.assertRaises(ImportFailure):
            Package(self.save(partition([]), ".xci"))
        with self.assertRaises(ImportFailure):
            Package(self.save(partition([]), ".nsz"))

    def test_copy_checks_size_hash_and_existing_output(self):
        with Package(self.save(partition([("a", b"data")]))) as package:
            entry = package.entries["a"]
            with self.assertRaisesRegex(ImportFailure, "size"):
                package.copy(entry, self.root / "wrong-size", size=5)
            with self.assertRaisesRegex(ImportFailure, "SHA-256"):
                package.copy(entry, self.root / "wrong-hash", digest="00" * 32)
            output = self.root / "existing"
            output.write_bytes(b"preserve")
            with self.assertRaises(FileExistsError):
                package.copy(entry, output)
            self.assertEqual(output.read_bytes(), b"preserve")


if __name__ == "__main__":
    unittest.main()
