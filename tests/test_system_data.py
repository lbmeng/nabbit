"""Exercise firmware selection with invented keys and original resource bytes."""

import hashlib
import io
import os
from pathlib import Path
import stat
import sys
import tempfile
import unittest
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from encrypted_fixtures import HEADER_KEY, TITLE_ID, keyset, nca, romfs
from import_system_data import identify, import_data, select_archives, validate_member
from nabbit_tools.package import ImportFailure


class SystemDataTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="nabbit-system-")
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.data = nca([(0, 0, romfs([("fixture.txt", b"Original system fixture\n")]))], 5)
        self.name = hashlib.sha256(self.data).hexdigest()[:32] + ".nca"
        self.keys = self.root / "synthetic.keys"
        self.keys.write_text(keyset(), encoding="utf-8")

    def test_identify_public_data(self):
        self.assertEqual(identify(io.BytesIO(self.data), len(self.data), HEADER_KEY), (TITLE_ID, 5))

    def test_reject_header_mismatch(self):
        for data, size, key in (
            (self.data, len(self.data) + 1, HEADER_KEY),
            (self.data[:300], len(self.data), HEADER_KEY),
            (self.data, len(self.data), bytes(range(32))),
        ):
            with self.assertRaises(ImportFailure):
                identify(io.BytesIO(data), size, key)

    def test_selection_and_duplicate(self):
        entry = (self.name, len(self.data), lambda mode: io.BytesIO(self.data))
        self.assertEqual(set(select_archives([entry], HEADER_KEY, {TITLE_ID})), {TITLE_ID})
        with self.assertRaisesRegex(ImportFailure, "multiple"):
            select_archives([entry, entry], HEADER_KEY, {TITLE_ID})
        with self.assertRaisesRegex(ImportFailure, "missing"):
            select_archives([entry], HEADER_KEY, {TITLE_ID + 1})

    def test_reject_unsafe_zip_entries(self):
        for name in ("../data.nca", "/data.nca", "C:/data.nca", "..\\data.nca"):
            with self.assertRaises(ImportFailure):
                validate_member(zipfile.ZipInfo(name))
        link = zipfile.ZipInfo("link.nca")
        link.external_attr = (stat.S_IFLNK | 0o777) << 16
        with self.assertRaises(ImportFailure):
            validate_member(link)

    @unittest.skipUnless(
        os.environ.get("NABBIT_TEST_NSTOOL"), "set NABBIT_TEST_NSTOOL for encrypted integration"
    )
    def test_real_extractor_directory_and_zip(self):
        directory = self.root / "ncas"
        directory.mkdir()
        (directory / self.name).write_bytes(self.data)
        archive = self.root / "firmware.zip"
        with zipfile.ZipFile(archive, "w") as z:
            z.writestr("firmware/" + self.name, self.data)
        for index, source in enumerate((directory, archive)):
            with self.subTest(source=source.name):
                output, work = self.root / f"out{index}", self.root / f"work{index}"
                result = import_data(
                    source,
                    self.keys,
                    Path(os.environ["NABBIT_TEST_NSTOOL"]),
                    output,
                    work,
                    {TITLE_ID},
                )
                image = (output / f"{TITLE_ID:016x}.bin").read_bytes()
                self.assertEqual(image[0x200 : 0x200 + 24], b"Original system fixture\n")
                self.assertEqual(
                    result["archives"][0]["nca_sha256"], hashlib.sha256(self.data).hexdigest()
                )
                with self.assertRaisesRegex(ImportFailure, "already exists"):
                    import_data(
                        source,
                        self.keys,
                        Path(os.environ["NABBIT_TEST_NSTOOL"]),
                        output,
                        self.root / "unused",
                        {TITLE_ID},
                    )

    @unittest.skipUnless(
        os.environ.get("NABBIT_TEST_NSTOOL"), "set NABBIT_TEST_NSTOOL for encrypted integration"
    )
    def test_reject_changed_archive(self):
        directory = self.root / "bad"
        directory.mkdir()
        (directory / self.name).write_bytes(self.data[:-1] + bytes([self.data[-1] ^ 1]))
        output = self.root / "output"
        with self.assertRaisesRegex(ImportFailure, "hash"):
            import_data(
                directory,
                self.keys,
                Path(os.environ["NABBIT_TEST_NSTOOL"]),
                output,
                self.root / "work",
                {TITLE_ID},
            )
        self.assertFalse(output.exists())


if __name__ == "__main__":
    unittest.main()
