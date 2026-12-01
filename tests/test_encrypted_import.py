"""Opt-in checks using real NSTool and only synthetic encrypted content."""

import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

from import_fixtures import gamecard, partition


class EncryptedImportTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        tool = os.environ.get("NABBIT_TEST_NSTOOL")
        if not tool:
            raise unittest.SkipTest("set NABBIT_TEST_NSTOOL to opt into the real backend test")
        cls.tool = Path(tool).resolve(strict=True)
        from encrypted_fixtures import encrypted_package_files, keyset

        cls.files = staticmethod(encrypted_package_files)
        cls.keyset = staticmethod(keyset)
        cls.script = Path(__file__).resolve().parents[1] / "tools/import_game.py"

    def setUp(self):
        self.directory = tempfile.TemporaryDirectory(prefix="encrypted-import-")
        self.addCleanup(self.directory.cleanup)
        self.root = Path(self.directory.name)
        self.keys = self.root / "synthetic.keys"
        self.keys.write_text(self.keyset())

    def run_import(self, source, label, *extra):
        output = self.root / (label + " output")
        work = self.root / (label + " scratch")
        command = [
            sys.executable,
            "-B",
            str(self.script),
            str(source),
            "--out",
            str(output),
            "--keys",
            str(self.keys),
            "--nstool",
            str(self.tool),
            "--work-dir",
            str(work),
            *extra,
        ]
        result = subprocess.run(command, capture_output=True, text=True, timeout=30)
        return result, output, work

    def test_encrypted_nsp_and_xci(self):
        for suffix, encoder in ((".nsp", partition), (".xci", gamecard)):
            source = self.root / ("base" + suffix)
            source.write_bytes(encoder(self.files()))
            result, output, _ = self.run_import(source, suffix[1:])
            self.assertEqual(result.returncode, 0, result.stderr)
            manifest = json.loads((output / "import.json").read_text())
            self.assertEqual(manifest["backend"]["version"], "1.9.2")
            self.assertEqual(manifest["process"]["architecture"], "aarch32")
            self.assertEqual(manifest["display_version"], "test-0")
            self.assertEqual((output / "romfs/version.txt").read_text(), "synthetic version 0\n")
            self.assertFalse((output / ".import-incomplete").exists())

    def test_outer_containers_match_nstool_reference_extraction(self):
        files = self.files()
        for suffix, encoder, kind, flags in (
            (".nsp", partition, "pfs", ["-x"]),
            (".xci", gamecard, "xci", ["-x", "/secure"]),
        ):
            source = self.root / ("reference" + suffix)
            source.write_bytes(encoder(files))
            destination = self.root / ("reference output" + suffix)
            command = [
                str(self.tool),
                "-k",
                str(self.keys),
                "-t",
                kind,
                *flags,
                str(destination),
                str(source),
            ]
            result = subprocess.run(command, capture_output=True, text=True, timeout=30)
            self.assertEqual(result.returncode, 0, "NSTool rejected the synthetic container layout")
            for name, expected in files:
                self.assertEqual((destination / name).read_bytes(), expected)

    def test_complete_update_nca_with_base_argument(self):
        source, update = self.root / "base.xci", self.root / "update.nsp"
        source.write_bytes(gamecard(self.files()))
        update.write_bytes(partition(self.files(65536, patch=True)))
        result, output, _ = self.run_import(source, "updated", "--update", str(update))
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual((output / "romfs/version.txt").read_text(), "synthetic version 65536\n")
        self.assertFalse((output / "romfs/removed.txt").exists())
        manifest = json.loads((output / "import.json").read_text())
        self.assertEqual(manifest["effective_version"], 65536)

    def test_rights_managed_program_uses_bundled_common_ticket(self):
        source = self.root / "ticketed.nsp"
        source.write_bytes(partition(self.files(ticket=True)))
        result, output, _ = self.run_import(source, "ticketed")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertTrue((output / "exefs/main").is_file())
        self.assertFalse(list(output.rglob("*.tik")))

    def test_missing_body_key_cannot_publish_partial_extraction(self):
        source = self.root / "base.nsp"
        source.write_bytes(partition(self.files()))
        self.keys.write_text(self.keyset(body=False))
        result, output, work = self.run_import(source, "missing key")
        self.assertEqual(result.returncode, 1)
        self.assertIn("NSTool extraction failed", result.stderr)
        self.assertFalse(output.exists())
        self.assertNotIn(self.keyset(body=False).split(" = ")[1].strip(), result.stderr)
        records = [json.loads(line) for line in (work / "backend.jsonl").read_text().splitlines()]
        self.assertTrue(any(record["unreadable_partition"] for record in records))


if __name__ == "__main__":
    unittest.main()
