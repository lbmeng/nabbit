"""Check save round trips, recovery and rejection without private game data."""

import hashlib
import json
from pathlib import Path
import stat
import sys
import tempfile
import unittest
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from link_fixtures import linked_entry
import native_storage as saves
from native_storage import DEFAULT_PROFILE
from nabbit_tools.preparation import exclusive_lock


class SaveTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(prefix="nabbit-save-manager-")
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.user = self.root / "用户 空格"
        self.store = saves.Saves(self.user, DEFAULT_PROFILE)
        self.generation = self.store.root / "gen-0000000000000001"
        (self.generation / "nested 空格/empty").mkdir(parents=True)
        (self.generation / "one.dat").write_bytes(b"original save")
        (self.generation / "nested 空格/two.dat").write_bytes(bytes(range(256)))
        (self.store.root / "current").write_text(self.generation.name, encoding="ascii")
        self.archive = self.root / "export.zip"

    def assert_original(self):
        self.assertEqual((self.store.root / "current").read_text(), self.generation.name)
        self.assertEqual((self.generation / "one.dat").read_bytes(), b"original save")
        self.assertFalse(list(self.store.root.glob("pending-import-*")))
        self.assertFalse(list(self.store.root.glob("current-import-*.tmp")))

    def archive_with(self, manifest, entries):
        with zipfile.ZipFile(self.archive, "w") as archive:
            archive.writestr("manifest.json", json.dumps(manifest))
            for name, data in entries.items():
                archive.writestr(name, data)

    def manifest(self, name="one.dat", data=b"replacement"):
        return {
            "schema": 1,
            "title": saves.TITLE,
            "directories": [],
            "files": {name: {"size": len(data), "sha256": hashlib.sha256(data).hexdigest()}},
        }

    def test_export_restore_and_backup_preserve_committed_generation(self):
        self.store.export(self.archive)
        with zipfile.ZipFile(self.archive) as archive:
            self.assertEqual(archive.read("files/one.dat"), b"original save")
        result = self.store.restore(self.archive)
        self.assertEqual(result["generation"], "gen-0000000000000002")
        self.assertTrue(Path(result["backup"]).is_file())
        self.assertTrue((self.store.root / result["generation"] / "nested 空格/empty").is_dir())
        self.assertEqual((self.generation / "one.dat").read_bytes(), b"original save")
        other = saves.Saves(self.user, "f" * 32)
        restored = other.restore(self.archive)
        self.assertIsNone(restored["backup"])
        self.assertEqual(
            (other.root / restored["generation"] / "one.dat").read_bytes(), b"original save"
        )
        self.assertNotEqual(other.root, self.store.root)

    def test_import_raw_folder_and_recover_backup(self):
        raw = self.root / "raw"
        raw.mkdir()
        (raw / "one.dat").write_bytes(b"new progress")
        result = self.store.restore(raw)
        self.assertEqual(
            (self.store.root / result["generation"] / "one.dat").read_bytes(), b"new progress"
        )
        recovered = self.store.restore(result["backup"])
        self.assertEqual(
            (self.store.root / recovered["generation"] / "one.dat").read_bytes(), b"original save"
        )
        self.assertTrue(Path(recovered["backup"]).is_file())

    def test_lock_excludes_export_import_and_cleanup(self):
        self.store.export(self.archive)
        with exclusive_lock(self.store.root / "lock", "lock busy"):
            for action in (
                lambda: self.store.export(self.root / "blocked.zip"),
                lambda: self.store.restore(self.archive),
                lambda: self.store.prune(),
            ):
                with self.assertRaisesRegex(ValueError, "Close the game|请先关闭使用此档案的游戏"):
                    action()
        self.assert_original()

    def test_checksum_failure_and_atomic_publish_failure_preserve_current(self):
        self.archive_with(self.manifest(), {"files/one.dat": b"wrong value"})
        with self.assertRaises(ValueError):
            self.store.restore(self.archive)
        self.assert_original()
        self.store.export(self.archive)
        with self.assertRaises(ValueError):
            self.store.restore(self.archive, interrupt=True)
        self.assert_original()
        # A file in place of the backup directory must also block publication
        moved = self.store.backups.with_name("saved")
        self.store.backups.rename(moved)
        self.store.backups.write_bytes(b"unwritable")
        with self.assertRaises(ValueError):
            self.store.restore(self.archive)
        self.assert_original()
        self.store.backups.unlink()
        moved.rename(self.store.backups)
        result = self.store.restore(self.archive)
        self.assertEqual(result["generation"], "gen-0000000000000003")

    def test_unsafe_names_inventory_and_foreign_game_are_rejected(self):
        for name in (
            "../escape",
            "/absolute",
            "C:/outside",
            "dir\\file",
            "NUL",
            "dir/../bad",
            "file.",
            "file ",
        ):
            self.archive_with(self.manifest(name), {"files/" + name: b"replacement"})
            with self.assertRaises(ValueError):
                self.store.restore(self.archive)
            self.assert_original()
        bad = self.manifest()
        bad["files"]["ONE.dat"] = bad["files"]["one.dat"]
        self.archive_with(bad, {"files/one.dat": b"replacement", "files/ONE.dat": b"replacement"})
        with self.assertRaises(ValueError):
            self.store.restore(self.archive)
        for mutation in (
            {"schema": 2},
            {"title": "another game"},
            {"directories": ["missing/parent"]},
        ):
            self.archive_with(dict(self.manifest(), **mutation), {"files/one.dat": b"replacement"})
            with self.assertRaises(ValueError):
                self.store.restore(self.archive)
        self.assert_original()

    def test_archive_links_duplicate_entries_and_size_limits_are_rejected(self):
        self.archive_with(self.manifest(), {"files/one.dat": b"replacement"})
        with zipfile.ZipFile(self.archive, "a") as archive:
            link = zipfile.ZipInfo("files/link")
            link.external_attr = (stat.S_IFLNK | 0o777) << 16
            archive.writestr(link, "../outside")
        with self.assertRaises(ValueError):
            self.store.restore(self.archive)
        self.store.export(self.archive)
        oversized = self.manifest()
        oversized["files"]["one.dat"]["size"] = 512 * 1024 * 1024 + 1
        self.archive_with(oversized, {"files/one.dat": b"x"})
        with self.assertRaises(ValueError):
            self.store.restore(self.archive)
        self.archive_with(dict(self.manifest(), directories=[str(i) for i in range(4096)]), {})
        with self.assertRaises(ValueError):
            self.store.restore(self.archive)
        self.store.export(self.archive)
        with zipfile.ZipFile(self.archive, "a") as archive:
            with self.assertWarns(UserWarning):
                archive.writestr("manifest.json", "{}")
        with self.assertRaises(ValueError):
            self.store.restore(self.archive)
        self.assert_original()

    def test_import_legacy_zip_and_export_unicode(self):
        data = b"previous version"
        self.archive_with(self.manifest("存档.dat", data), {"files/存档.dat": data})
        self.store.restore(self.archive)
        self.store.export(self.archive)
        with zipfile.ZipFile(self.archive) as archive:
            self.assertEqual(archive.read("files/存档.dat"), data)
            self.assertIsNone(archive.testzip())
        collision = self.manifest("Straße")
        collision["files"]["STRASSE"] = collision["files"]["Straße"]
        self.archive_with(
            collision, {"files/Straße": b"replacement", "files/STRASSE": b"replacement"}
        )
        with self.assertRaises(ValueError):
            self.store.restore(self.archive)

    def test_cleanup_retains_current_even_when_older_and_keeps_backups(self):
        backup = self.store.backup()
        for number in range(2, 9):
            (self.store.root / f"gen-{number:016x}").mkdir()
        pending = self.store.root / "pending-uncommitted"
        pending.mkdir()
        removed = self.store.prune(5)
        self.assertEqual(removed, [f"gen-{number:016x}" for number in (4, 3, 2)])
        self.assertTrue(backup.is_file() and pending.is_dir())
        self.assert_original()

    def test_internal_paths_and_corrupt_pointer_are_not_overwritten(self):
        with self.assertRaises(ValueError):
            self.store.export(self.store.root / "current")
        with self.assertRaises(ValueError):
            self.store.restore(self.user)
        self.assert_original()
        self.store.export(self.archive)
        (self.store.root / "current").write_bytes(b"bad pointer")
        with self.assertRaises(ValueError):
            self.store.restore(self.archive)
        self.assertEqual((self.store.root / "current").read_bytes(), b"bad pointer")

    def test_linked_generation_is_not_read_or_removed(self):
        outside = self.root / "outside"
        outside.mkdir()
        (outside / "keep").write_bytes(b"outside")
        link = self.generation / "link"
        with linked_entry(link, outside):
            with self.assertRaises(ValueError):
                self.store.export(self.archive)
        self.assertEqual((outside / "keep").read_bytes(), b"outside")


if __name__ == "__main__":
    unittest.main()
