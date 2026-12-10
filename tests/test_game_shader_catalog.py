import io
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from nabbit_tools.shader_catalog import Catalog, HEADER, STAGE
from test_shader_resources import bnsh

EXECUTABLE = sys.argv.pop(1)


class NativeCatalogTests(unittest.TestCase):
    def test_writer_reader_contract_and_damaged_inputs(self):
        catalog = Catalog()
        for stage in range(6):
            catalog.scan(bnsh(stage), "fixture")
        stream = io.BytesIO()
        catalog.write(stream)
        encoded = stream.getvalue()
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "catalog.bin"
            path.write_bytes(encoded)
            result = subprocess.run([EXECUTABLE, str(path)], capture_output=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertIn(b"6 shaders, 6 programs", result.stdout)
            for size in (0, 8, 31, 32, 0x100, len(encoded) - 1):
                path.write_bytes(encoded[:size])
                self.assertEqual(
                    subprocess.run([EXECUTABLE, str(path)], capture_output=True).returncode, 2
                )
            for offset, fmt, value in (
                (8, "I", 2),
                (12, "I", 65537),
                (20, "I", 1),
                (24, "Q", 0),
                (32, "I", 6),
                (36, "I", 0x101),
                (48, "I", 1025),
                (64, "Q", len(encoded)),
                (HEADER.size + 6 * STAGE.size, "I", 6),
            ):
                damaged = bytearray(encoded)
                struct.pack_into("<" + fmt, damaged, offset, value)
                path.write_bytes(damaged)
                with self.subTest(offset=offset):
                    self.assertEqual(
                        subprocess.run([EXECUTABLE, str(path)], capture_output=True).returncode, 2
                    )


if __name__ == "__main__":
    unittest.main()
