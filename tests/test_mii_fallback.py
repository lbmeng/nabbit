"""Validate firmware-free Mii files and independently extract their RomFS."""

import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from generate_mii_fallback import generate, resource_files


class MiiFallback(unittest.TestCase):
    def test_allocations_aligned(self):
        files = resource_files()
        self.assertEqual(
            set(files),
            {
                "NXTextureLowLinear.dat",
                "NXTextureLowSRGB.dat",
                "NXTextureMidLinear.dat",
                "NXTextureMidSRGB.dat",
                "ShapeMid.dat",
                "ShapeHigh.dat",
            },
        )
        for name, data in files.items():
            parts = 11 if name.startswith("NXTexture") else 12
            sizes = struct.unpack_from(f"<{parts}I", data, 12)
            alignments = struct.unpack_from(f"<{parts}I", data, 12 + 4 * parts)
            self.assertTrue(all(size >= 32 for size in sizes))
            self.assertTrue(all(a >= 4096 and a & (a - 1) == 0 for a in alignments))

    def test_every_default_texture_has_a_bounded_blank_tile(self):
        for name, data in resource_files().items():
            if not name.startswith("NXTexture"):
                continue
            self.assertEqual(struct.unpack_from("<4s2I", data), (b"NXTR", 1, len(data)))
            for position in range(0x64, 0x2428, 0x1C):
                entry = struct.unpack_from("<5I2H2B", data, position)
                offset, size, stored, flags, alignment, width, height, fmt, levels = entry
                self.assertGreaterEqual(offset, 0x2428)
                self.assertLessEqual(offset + stored, len(data))
                self.assertEqual(
                    (flags, alignment, width, height, fmt, levels), (0x806, 512, 8, 8, 3, 1)
                )
                self.assertEqual(size, 512)
                self.assertEqual(zlib.decompress(data[offset : offset + stored]), bytes(size))

    def test_every_shape_has_bounded_zero_area_geometry(self):
        for name in ("ShapeMid.dat", "ShapeHigh.dat"):
            data = resource_files()[name]
            # Read as the consumer does: every indexed shape has valid buffers,
            # including facelines which can be drawn without a presence check.
            for position in range(0x6C, 0x12704, 0x58):
                values = struct.unpack_from("<22I", data, position)
                offset, size, stored = values[:3]
                self.assertGreaterEqual(offset, 0x14DD4)
                self.assertLessEqual(offset + stored, len(data))
                mesh = zlib.decompress(data[offset : offset + stored])
                self.assertEqual(len(mesh), size)
                for attribute in range(5):
                    self.assertLessEqual(values[4 + attribute] + values[9 + attribute], size)
                self.assertEqual(values[9], 8)
                index_offset, index_size = values[14:16]
                self.assertLessEqual(index_offset + index_size, size)
                self.assertEqual(struct.unpack_from("<3H", mesh, index_offset), (0, 0, 0))
                self.assertFalse(any(mesh[:8]))

    def test_deterministic_generation_and_c_header(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            binary, header = root / "fallback.bin", root / "fallback.h"
            generate(binary, header)
            first = binary.read_bytes()
            self.assertEqual(struct.unpack_from("<Q", first)[0], 0x50)
            values = header.read_text().split("{", 1)[1].split("}", 1)[0]
            self.assertEqual(
                bytes(int(v.strip(), 16) for v in values.split(",") if v.strip()), first
            )
            generate(binary, header)
            self.assertEqual(binary.read_bytes(), first)

    @unittest.skipUnless(os.environ.get("NABBIT_TEST_NSTOOL"), "NSTool not configured")
    def test_independent_romfs_extraction(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            binary = root / "fallback.bin"
            generate(binary)
            result = subprocess.run(
                [
                    os.environ["NABBIT_TEST_NSTOOL"],
                    "-t",
                    "romfs",
                    "-x",
                    str(root / "files"),
                    str(binary),
                ],
                capture_output=True,
                timeout=30,
            )
            self.assertEqual(result.returncode, 0)
            actual = {p.name: p.read_bytes() for p in (root / "files").iterdir()}
            self.assertEqual(actual, resource_files())


if __name__ == "__main__":
    unittest.main()
