"""Check the preparation worker side of the shared release journal."""

from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from nabbit_tools.preparation import atomic_json, read_json
from nabbit_tools.process import PreparationError
from nabbit_tools.releases import activate_release, recover_activation


class ReleaseTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(prefix="nabbit-releases-")
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name).resolve() / "安装 空格"
        self.root.mkdir()
        self.a, self.b, self.c = [
            {"directory": str(self.root / name), "files": {name: {}}, "graphics": {}}
            for name in ("first", "second", "third")
        ]
        activate_release(self.root, self.a)
        activate_release(self.root, self.b)

    def current(self):
        return read_json(self.root / "current-build.json")

    def test_failed_pointer_publication_recovers_previous(self):
        def fail(path, value):
            if Path(path).name == "current-build.json":
                raise OSError("simulated disk failure")
            atomic_json(path, value)

        with patch("nabbit_tools.releases.atomic_json", side_effect=fail):
            with self.assertRaises(OSError):
                activate_release(self.root, self.c)
        self.assertEqual(self.current(), self.b)
        recover_activation(self.root)
        self.assertEqual(read_json(self.root / "previous-build.json"), self.a)
        self.assertFalse((self.root / "release-transition.json").exists())

    def test_completed_activation_recovers_after_cleanup_interruption(self):
        journal = self.root / "release-transition.json"
        unlink = Path.unlink

        def interrupted(path, *args, **kwargs):
            if path == journal:
                raise OSError("interrupted cleanup")
            return unlink(path, *args, **kwargs)

        with patch.object(Path, "unlink", interrupted):
            activate_release(self.root, self.c)
        self.assertEqual(self.current(), self.c)
        self.assertTrue(journal.exists())
        recover_activation(self.root)
        self.assertEqual(read_json(self.root / "previous-build.json"), self.b)
        self.assertFalse(journal.exists())

    def test_cache_refresh_does_not_replace_the_rollback_version(self):
        refreshed = dict(self.b, graphics={**self.b["graphics"], "driver_version": 99})
        activate_release(self.root, refreshed)
        self.assertEqual(self.current(), refreshed)
        self.assertEqual(read_json(self.root / "previous-build.json"), self.a)

    def test_unknown_journal_is_rejected(self):
        atomic_json(self.root / "release-transition.json", {"schema": 9})
        with self.assertRaisesRegex(PreparationError, "invalid"):
            recover_activation(self.root)
        self.assertEqual(self.current(), self.b)


if __name__ == "__main__":
    unittest.main()
