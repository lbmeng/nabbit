"""Verify local RomFS packing with handwritten files and the independent NSTool reader."""

from contextlib import redirect_stdout
import io
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from pack_romfs import pack


class RomfsPacking(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="nabbit-romfs-")
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.source = self.root / "input"
        self.source.mkdir()
        (self.source / "nested" / "empty").mkdir(parents=True)
        self.files = {
            "root.txt": b"Root data\n",
            "nested/second.bin": bytes(range(256)) * 7,
            "nested/unicode-\u6d4b\u8bd5.txt": b"UTF-8 path\n",
            "empty.bin": b"",
        }
        for name, data in self.files.items():
            (self.source / name).write_bytes(data)
        self.output = self.root / "output.romfs"

    def test_header_extents_and_deterministic_output(self):
        pack(self.source, self.output)
        first = self.output.read_bytes()
        header = struct.unpack_from("<10Q", first)
        self.assertEqual(header[0], 0x50)
        self.assertEqual(header[9], 0x200)
        for offset, size in zip(header[1:9:2], header[2:9:2]):
            self.assertLessEqual(offset + size, len(first))
            self.assertEqual(offset % 4, 0)
        self.assertEqual(header[7] + header[8], len(first))
        pack(self.source, self.output)
        self.assertEqual(self.output.read_bytes(), first)

    def test_unicode_output_with_legacy_stdout(self):
        output = self.root / "离线 build" / "image.romfs"
        with redirect_stdout(io.StringIO()) as log:
            pack(self.source, output)
        self.assertEqual(log.getvalue(), "")
        expected = output.read_bytes()

        script = Path(__file__).resolve().parents[1] / "tools/pack_romfs.py"
        cli_output = output.with_name("cli.romfs")
        result = subprocess.run(
            [sys.executable, "-B", script, self.source, cli_output],
            env=dict(os.environ, PYTHONIOENCODING="cp1252:strict"),
            capture_output=True,
            check=True,
            timeout=15,
        )
        self.assertIn(str(cli_output.resolve()), result.stdout.decode("utf-8"))
        self.assertEqual(cli_output.read_bytes(), expected)

    def test_rejects_output_inside_source(self):
        with self.assertRaisesRegex(ValueError, "outside"):
            pack(self.source, self.source / "bad.romfs")

    @unittest.skipUnless(os.environ.get("NABBIT_TEST_NSTOOL"), "NSTool not configured")
    def test_independent_extraction(self):
        pack(self.source, self.output)
        extracted = self.root / "extracted"
        result = subprocess.run(
            [
                os.environ["NABBIT_TEST_NSTOOL"],
                "-t",
                "romfs",
                "-x",
                str(extracted),
                str(self.output),
            ],
            capture_output=True,
            timeout=30,
        )
        self.assertEqual(result.returncode, 0, "NSTool rejected the synthetic RomFS image")
        actual = {
            path.relative_to(extracted).as_posix(): path.read_bytes()
            for path in extracted.rglob("*")
            if path.is_file()
        }
        self.assertEqual(actual, self.files)
        self.assertTrue((extracted / "nested" / "empty").is_dir())


if __name__ == "__main__":
    unittest.main()
