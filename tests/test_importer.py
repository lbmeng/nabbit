from dataclasses import replace
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

from import_fixtures import cnmt, content_name, gamecard, partition
from link_fixtures import linked_entry
from nabbit_tools.content_meta import NABBIT_TITLE_ID
from nabbit_tools.importer import ImportOptions, check_tree, import_game, new_workspace, publish
from nabbit_tools.package import ImportFailure
from test_nso import fixture as nso_fixture


def package_files(version=0, update=False, related=None):
    program = b"program:" + str(version).encode()
    control = b"control:" + str(version).encode()
    metadata = b"meta:" + cnmt(
        [(1, 0, program), (3, 0, control)],
        title_id=NABBIT_TITLE_ID + (0x800 if update else 0),
        version=version,
        patch=update,
        related=related,
    )
    return [
        (content_name(metadata, meta=True), metadata),
        (content_name(program), program),
        (content_name(control), control),
    ]


class FakeBackend:
    """Model extraction results, without claiming to decrypt these stub NCAs."""

    def __init__(self, *_, missing=None):
        self.version = "1.9.2"
        self.calls = []
        self.missing = missing

    def check_version(self):
        return self.version

    def extract(self, source, destination, *, tickets=(), base=None):
        self.calls.append((source, destination, base, tickets))
        destination.mkdir()
        zero = destination / "0"
        zero.mkdir()
        content = source.read_bytes()
        if content.startswith(b"meta:"):
            (zero / "Application.cnmt").write_bytes(content[5:])
        elif content.startswith(b"program:"):
            version = int(content[8:])
            for name in ("main", "sdk", "rtld"):
                if name != self.missing:
                    (zero / name).write_bytes(nso_fixture())
            npdm = bytearray(0x80)
            npdm[:4] = b"META"
            npdm[0xC] = 4
            (zero / "main.npdm").write_bytes(npdm)
            romfs = destination / "1"
            romfs.mkdir()
            (romfs / "version.txt").write_text(str(version) + "\n")
            if version == 0:
                (romfs / "removed.txt").write_text("not present after the update\n")
        elif content.startswith(b"control:"):
            nacp = bytearray(0x4000)
            version = content[8:]
            nacp[0x3060 : 0x3060 + len(version)] = version
            (zero / "control.nacp").write_bytes(nacp)
        else:
            raise ImportFailure("synthetic backend received unknown content")


class ImporterTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.keys = self.root / "prod.keys"
        self.keys.write_text("private test marker\n")
        self.tool = self.root / "unused-stub-tool"
        self.tool.write_text("the fake backend is injected directly\n")
        self.source = self.root / "source.nsp"
        self.source.write_bytes(partition(package_files()))
        self.options = ImportOptions(
            self.source, self.root / "output", self.keys, self.tool, work_dir=self.root / "work"
        )
        self.backend = FakeBackend()

    def run_import(self, options=None):
        return import_game(options or self.options, backend_factory=lambda *args: self.backend)

    def test_nsp_and_xci_publish_the_same_layout(self):
        for extension, encode in ((".nsp", partition), (".xci", gamecard)):
            with self.subTest(extension=extension):
                source = self.root / ("game" + extension)
                source.write_bytes(encode(package_files()))
                output = self.root / ("out" + extension)
                options = replace(
                    self.options,
                    source=source,
                    output=output,
                    work_dir=self.root / ("work" + extension),
                )
                manifest = self.run_import(options)
                self.assertEqual(manifest["title_id"], f"{NABBIT_TITLE_ID:016x}")
                self.assertEqual(manifest["process"]["architecture"], "aarch32")
                self.assertEqual(manifest["game_support"], "unverified")
                self.assertEqual(manifest["display_version"], "0")
                self.assertTrue((output / "exefs/main").is_file())
                self.assertTrue((output / "romfs/version.txt").is_file())
                self.assertEqual(json.loads((output / "import.json").read_text()), manifest)
                self.assertFalse((output / ".import-incomplete").exists())
                self.assertFalse(list(output.rglob("*.keys")))
                self.assertFalse(list(output.rglob("*.nca")))
                self.assertNotIn("private test marker", (output / "import.json").read_text())
        self.assertEqual(self.keys.read_text(), "private test marker\n")

    def test_update_passes_base_nca_and_uses_reconstructed_tree(self):
        update = self.root / "update.nsp"
        update.write_bytes(partition(package_files(65536, update=True)))
        manifest = self.run_import(replace(self.options, update=update))
        self.assertEqual(manifest["effective_version"], 65536)
        output = self.options.output
        self.assertEqual((output / "romfs/version.txt").read_text(), "65536\n")
        self.assertFalse((output / "romfs/removed.txt").exists())
        patched = [call for call in self.backend.calls if call[2] is not None]
        self.assertEqual(len(patched), 1)
        self.assertEqual(patched[0][2].read_bytes(), b"program:0")

    def test_embedded_patch_is_selected(self):
        self.source.write_bytes(partition(package_files() + package_files(131072, update=True)))
        self.assertEqual(self.run_import()["effective_version"], 131072)

    def test_mismatched_update_is_rejected_before_publication(self):
        update = self.root / "other-update.nsp"
        update.write_bytes(partition(package_files(65536, update=True, related=1)))
        with self.assertRaisesRegex(ImportFailure, "matching"):
            self.run_import(replace(self.options, update=update))
        self.assertFalse(self.options.output.exists())

    def test_existing_output_is_never_overwritten(self):
        self.options.output.mkdir()
        saved = self.options.output / "save.bin"
        saved.write_bytes(b"keep")
        with self.assertRaisesRegex(ImportFailure, "already exists"):
            self.run_import()
        self.assertEqual(saved.read_bytes(), b"keep")
        self.assertFalse(self.options.work_dir.exists())

    def test_content_hash_failure_leaves_only_scratch_data(self):
        files = package_files()
        name, _ = files[1]
        files[1] = (name, b"different")
        self.source.write_bytes(partition(files))
        with self.assertRaisesRegex(ImportFailure, "mismatch|SHA-256"):
            self.run_import()
        self.assertFalse(self.options.output.exists())
        self.assertTrue(self.options.work_dir.is_dir())

    def test_missing_program_module_is_not_success(self):
        self.backend.missing = "rtld"
        with self.assertRaisesRegex(ImportFailure, "rtld"):
            self.run_import()
        self.assertFalse(self.options.output.exists())

    def test_incomplete_publication_has_no_success_record(self):
        payload = self.root / "payload"
        payload.mkdir()
        (payload / "exefs").mkdir()
        with patch("nabbit_tools.importer.shutil.copytree", side_effect=OSError("disk full")):
            with self.assertRaises(OSError):
                publish(payload, self.options.output, {"import_complete": True})
        self.assertTrue((self.options.output / ".import-incomplete").exists())
        self.assertFalse((self.options.output / "import.json").exists())

    def test_output_tree_rejects_directory_links(self):
        tree = self.root / "tree"
        tree.mkdir()
        outside = self.root / "target"
        outside.mkdir()
        with linked_entry(tree / "outside", outside):
            with self.assertRaisesRegex(ImportFailure, "link|reparse"):
                check_tree(tree)
            with patch.dict(os.environ, TMPDIR=str(tree / "outside")):
                with self.assertRaisesRegex(ImportFailure, "real directory"):
                    new_workspace(None)

    def test_output_tree_rejects_links(self):
        tree = self.root / "tree"
        tree.mkdir()
        try:
            (tree / "outside").symlink_to(self.keys)
        except OSError:
            self.skipTest("symlink creation unavailable on this host")
        with self.assertRaisesRegex(ImportFailure, "link|reparse"):
            check_tree(tree)

    def test_temp_base_and_private_workspace(self):
        base = self.root / "new base"
        with patch.dict(os.environ):
            os.environ.pop("TMPDIR", None)
            with self.assertRaisesRegex(ImportFailure, "configure TMPDIR"):
                new_workspace(None)
            os.environ["TMPDIR"] = "relative"
            with self.assertRaisesRegex(ImportFailure, "absolute"):
                new_workspace(None)
            os.environ["TMPDIR"] = str(self.source)
            with self.assertRaisesRegex(ImportFailure, "real directory"):
                new_workspace(None)
            os.environ["TMPDIR"] = str(base)
            first, second = new_workspace(None), new_workspace(None)
            self.assertTrue(first.is_dir() and second.is_dir())
            self.assertEqual(first.parent, base)
            self.assertEqual(second.parent, base)
            self.assertNotEqual(first, second)

    def test_reparse_attribute_rejects_directories_and_files(self):
        # Exercise the Windows attribute even without file symlink privileges
        import stat

        original = Path.lstat
        tree = self.root / "tree"
        tree.mkdir()
        entry = tree / "file"
        entry.touch()
        for target in (tree, entry):

            def attributes(path):
                status = original(path)
                if path == target:
                    return SimpleNamespace(
                        st_mode=status.st_mode, st_file_attributes=stat.FILE_ATTRIBUTE_REPARSE_POINT
                    )
                return status

            with self.subTest(target=target.name), patch.object(Path, "lstat", attributes):
                with self.assertRaisesRegex(ImportFailure, "link|reparse"):
                    check_tree(tree)
                if target == tree:
                    with patch.dict(os.environ, TMPDIR=str(tree)):
                        with self.assertRaisesRegex(ImportFailure, "real directory"):
                            new_workspace(None)

    @unittest.skipIf(os.name == "nt", "POSIX directory ownership and modes")
    def test_unsafe_temp_base_is_rejected(self):
        unsafe = self.root / "unsafe"
        unsafe.mkdir()
        unsafe.chmod(0o755)
        with patch.dict(os.environ, {"TMPDIR": str(unsafe)}):
            with self.assertRaisesRegex(ImportFailure, "0700"):
                new_workspace(None)

    def test_cli_rejects_invalid_limits_before_executing_tools(self):
        script = Path(__file__).resolve().parents[1] / "tools/import_game.py"
        args = [
            sys.executable,
            "-B",
            str(script),
            str(self.source),
            "--out",
            str(self.options.output),
            "--keys",
            str(self.keys),
            "--nstool",
            str(self.tool),
        ]
        for flag, value in (("--title-id", "bad"), ("--timeout", "nan"), ("--timeout", "0")):
            result = subprocess.run(args + [flag, value], capture_output=True, text=True)
            self.assertEqual(result.returncode, 2)
        self.assertFalse(self.options.output.exists())


if __name__ == "__main__":
    unittest.main()
