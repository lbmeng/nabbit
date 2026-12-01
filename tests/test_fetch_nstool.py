import hashlib
import io
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import zipfile

import fetch_nstool
from nabbit_tools.package import ImportFailure


class FetchTests(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)

    def archive(self, name="nstool"):
        buffer = io.BytesIO()
        with zipfile.ZipFile(buffer, "w") as package:
            package.writestr(name, b"synthetic executable bytes")
        return buffer.getvalue()

    def test_verified_archive_and_provenance(self):
        data = self.archive()
        asset = ("test", "nstool", hashlib.sha256(data).hexdigest())
        with (
            patch.dict(fetch_nstool.ASSETS, {"test": asset}),
            patch("fetch_nstool.urllib.request.urlopen", return_value=io.BytesIO(data)),
        ):
            path = fetch_nstool.fetch(self.root / "tool", "test")
        self.assertEqual(path.read_bytes(), b"synthetic executable bytes")
        self.assertTrue((path.parent / "source.json").is_file())

    def test_bad_checksum_does_not_publish_an_executable(self):
        with patch("fetch_nstool.urllib.request.urlopen", return_value=io.BytesIO(self.archive())):
            with self.assertRaisesRegex(ImportFailure, "SHA-256"):
                fetch_nstool.fetch(self.root / "bad", "linux-x64")
        self.assertFalse((self.root / "bad/nstool").exists())

    def test_archive_paths_cannot_escape_destination(self):
        data = self.archive("../outside")
        asset = ("test", "nstool", hashlib.sha256(data).hexdigest())
        with (
            patch.dict(fetch_nstool.ASSETS, {"test": asset}),
            patch("fetch_nstool.urllib.request.urlopen", return_value=io.BytesIO(data)),
        ):
            with self.assertRaisesRegex(ImportFailure, "layout"):
                fetch_nstool.fetch(self.root / "tool", "test")
        self.assertFalse((self.root / "outside").exists())

    def test_existing_installation_is_preserved(self):
        with patch("fetch_nstool.urllib.request.urlopen") as request:
            with self.assertRaises(FileExistsError):
                fetch_nstool.fetch(self.root, "linux-x64")
            request.assert_not_called()


if __name__ == "__main__":
    unittest.main()
