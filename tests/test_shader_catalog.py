import io
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch

from nabbit_tools.nso import FormatError
from nabbit_tools.shader_catalog import ABSENT, Catalog, HEADER, MAGIC, PROGRAM, STAGE, read_catalog
from test_archive import sarc
from test_shader_resources import bnsh


class ShaderCatalogTests(unittest.TestCase):
    def test_nested_archives_deduplicate_programs(self):
        catalog = Catalog()
        resource = sarc(name=b"nested.sarc\0", payload=sarc(name=b"shader.bnsh\0", payload=bnsh()))
        catalog.scan(resource, "first.szs")
        catalog.scan(resource, "second.szs")
        self.assertEqual(len(catalog.shaders), 1)
        self.assertEqual(len(catalog.programs), 1)
        self.assertEqual(len(catalog.sources), 2)
        self.assertIn("!nested.sarc!shader.bnsh@0", catalog.sources[0]["resource"])

    def test_catalog_binary_offsets_and_stage_metadata(self):
        catalog = Catalog()
        for stage in range(6):
            catalog.scan(bnsh(stage), "stage")
        stream = io.BytesIO()
        catalog.write(stream)
        data = stream.getvalue()
        self.assertEqual(HEADER.unpack_from(data), (MAGIC, 2, 6, 6, 0, len(data)))
        end = HEADER.size + 6 * STAGE.size + 6 * PROGRAM.size
        for index, shader in enumerate(catalog.shaders):
            stage, constants, size, length, x, y, z, reserved, offset, pad = STAGE.unpack_from(
                data, HEADER.size + index * STAGE.size
            )
            self.assertEqual((stage, constants, size, length), (index, 0x100, 0, 0x100))
            self.assertEqual((x, y, z, reserved, pad), (1, 1, 1, 0, 0))
            self.assertGreaterEqual(offset, end)
            self.assertEqual(offset % 16, 0)
            self.assertEqual(data[offset : offset + length], shader.code)
            program = PROGRAM.unpack_from(data, HEADER.size + 6 * STAGE.size + index * PROGRAM.size)
            self.assertEqual(program[index], index)
            self.assertEqual(program.count(ABSENT), 5)
            end = offset + length
        self.assertEqual(end, len(data))
        restored = read_catalog(data)
        self.assertEqual(restored.shaders, catalog.shaders)
        self.assertEqual(restored.programs, catalog.programs)

    def test_shared_memory_round_trip_and_legacy_catalog(self):
        resource = bnsh(5)
        struct.pack_into("<I", resource, 0x954, 800)
        catalog = Catalog()
        catalog.scan(resource, "shared")
        stream = io.BytesIO()
        catalog.write(stream)
        data = bytearray(stream.getvalue())
        self.assertEqual(next(iter(read_catalog(bytes(data)).shaders)).shared_memory, 800)
        struct.pack_into("<I", data, 8, 1)
        with self.assertRaises(FormatError):
            read_catalog(bytes(data))
        struct.pack_into("<I", data, HEADER.size + 28, 0)
        self.assertEqual(next(iter(read_catalog(bytes(data)).shaders)).shared_memory, 0)

    def test_embedded_literal_is_not_a_container(self):
        catalog = Catalog()
        catalog.scan(b"literal: BNSH\0\0\0\0", "main")
        self.assertFalse(catalog.shaders)
        catalog.scan(b"prefix" + bnsh() + b"tail", "main")
        self.assertEqual(len(catalog.shaders), 1)

    def test_bad_nested_resources_are_not_silently_skipped(self):
        data = bnsh()
        struct.pack_into("<I", data, 0x1C, 0x10000000)
        with self.assertRaises(FormatError):
            Catalog().scan(sarc(payload=data), "broken")
        with self.assertRaises(FormatError):
            Catalog().scan(b"BNSH\0\0\0\0", "truncated")

    def test_nesting_budget(self):
        data = bnsh()
        for _ in range(10):
            data = sarc(payload=data)
        with self.assertRaises(FormatError):
            Catalog().scan(data, "too-deep")

    def test_mapped_file_is_closed_after_failure(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "资源.bin"
            data = bnsh()
            struct.pack_into("<I", data, 0x900, 0xFFFFFFFF)
            path.write_bytes(data)
            with self.assertRaisesRegex(FormatError, "resource-name"):
                Catalog().scan_file(path, "resource-name")
            path.unlink()

    def test_cancel_during_discovery_and_output(self):
        cancelled = False

        def check():
            if cancelled:
                raise InterruptedError("cancelled")

        catalog = Catalog(check)
        catalog.scan(bnsh(), "shader")
        cancelled = True
        with self.assertRaises(InterruptedError):
            catalog.scan(bnsh(), "shader")
        with self.assertRaises(InterruptedError):
            catalog.write(io.BytesIO())

    def test_resource_cache_repairs_damage_and_reuses_identical_inputs(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            source = root / "source.bin"
            source.write_bytes(bnsh())
            cache = root / "cache"
            self.assertFalse(Catalog().scan_cached(source, "first", cache))
            second = Catalog()
            with patch.object(Catalog, "scan_file", side_effect=AssertionError("cache miss")):
                self.assertTrue(second.scan_cached(source, "second", cache))
            self.assertEqual(second.sources[0]["resource"], "second@0")
            for path in cache.glob("*.bin"):
                path.write_bytes(b"corrupt")
            self.assertFalse(Catalog().scan_cached(source, "repaired", cache))
            source.write_bytes(bnsh(1))
            self.assertFalse(Catalog().scan_cached(source, "changed", cache))
            self.assertEqual(len(list(cache.glob("*.bin"))), 2)

    def test_failed_output_preserves_previous_catalog(self):
        from nabbit_tools.shader_catalog import write_catalog

        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "catalog.bin"
            path.write_bytes(b"previous")

            def cancelled():
                raise InterruptedError("cancelled")

            catalog = Catalog()
            catalog.scan(bnsh(), "shader")
            catalog.check = cancelled
            with self.assertRaises(InterruptedError):
                write_catalog(path, catalog)
            self.assertEqual(path.read_bytes(), b"previous")
            self.assertEqual(list(path.parent.glob("*.tmp")), [])


if __name__ == "__main__":
    unittest.main()
