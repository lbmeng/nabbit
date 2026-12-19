"""Release activation and rollback preserve the usable installation on failure."""

import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from nabbit_tools.host import GAME
from nabbit_tools.preparation import atomic_json, installation_lock, read_json, file_digest
from nabbit_tools.process import Cancelled, PreparationError
from nabbit_tools.releases import (
    activate_release,
    recover_activation,
    rollback_release,
    running_programs,
)
from nabbit_tools.releases import prewarm_release
from prepare_game import PRODUCT_FILES, product_inventory


@patch("nabbit_tools.i18n.LANGUAGE", "en")
class ReleaseTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(prefix="nabbit-releases-")
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name).resolve() / "安装 空格"
        (self.root / "runtime").mkdir(parents=True)
        (self.root / "graphics").mkdir()
        self.catalog = self.root / "graphics" / "test.bin"
        self.catalog.write_bytes(b"synthetic catalog")
        self.a = self.release("first")
        self.b = self.release("second")
        self.c = self.release("third")
        self.save = self.root / "save" / "progress.bin"
        self.save.parent.mkdir()
        self.save.write_bytes(b"keep user progress")
        activate_release(self.root, self.a)
        activate_release(self.root, self.b)

    def release(self, name):
        directory = self.root / "releases" / name
        for relative in (*PRODUCT_FILES, "licenses/test.txt"):
            path = directory / relative
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(name.encode())
        (directory / GAME).chmod(0o755)
        return {
            "schema": 1,
            "directory": str(directory),
            "files": product_inventory(directory),
            "graphics_prepared": True,
            "graphics": {
                "runtime": str(self.root / "runtime"),
                "programs": 2,
                "catalog_sha256": file_digest(self.catalog),
            },
        }

    def current(self):
        return read_json(self.root / "current-build.json")

    def test_rollback_and_redo_verify_and_keep_user_data(self):
        with patch(
            "nabbit_tools.releases.prewarm_release",
            side_effect=lambda root, release, notify, cancelled: release,
        ) as warm:
            self.assertEqual(rollback_release(self.root), self.a)
            self.assertEqual(self.current(), self.a)
            self.assertEqual(read_json(self.root / "previous-build.json"), self.b)
            self.assertEqual(rollback_release(self.root), self.b)
            self.assertEqual(warm.call_count, 2)
        self.assertEqual(self.save.read_bytes(), b"keep user progress")

    def test_damaged_previous_and_running_game_do_not_change_current(self):
        with patch("nabbit_tools.releases.running_programs", return_value=[123]):
            with self.assertRaisesRegex(PreparationError, "Close games"):
                rollback_release(self.root)
        (Path(self.a["directory"]) / "generated/main.bin").write_bytes(b"damage")
        with self.assertRaisesRegex(PreparationError, "damaged"):
            rollback_release(self.root)
        self.assertEqual(self.current(), self.b)

    def test_task_lock_excludes_rollback(self):
        with installation_lock(self.root):
            for lang, message in (("en", "Another preparation"), ("zh", "正在使用此安装目录")):
                with (
                    patch("nabbit_tools.i18n.LANGUAGE", lang),
                    self.assertRaisesRegex(PreparationError, message),
                ):
                    rollback_release(self.root)
        self.assertEqual(self.current(), self.b)

    def test_cancel_before_activation_keeps_both_versions(self):
        with self.assertRaises(Cancelled):
            rollback_release(self.root, cancelled=lambda: True)
        with patch("nabbit_tools.releases.prewarm_release", side_effect=Cancelled("cancelled")):
            with self.assertRaises(Cancelled):
                rollback_release(self.root)
        self.assertEqual(self.current(), self.b)
        self.assertEqual(read_json(self.root / "previous-build.json"), self.a)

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

    def test_failed_prewarm_preserves_release(self):
        with patch(
            "nabbit_tools.releases.prewarm_release", side_effect=PreparationError("GPU failure")
        ):
            with self.assertRaisesRegex(PreparationError, "GPU failure"):
                rollback_release(self.root)
        self.assertEqual(self.current(), self.b)
        self.assertEqual(read_json(self.root / "previous-build.json"), self.a)

    def test_cache_refresh_does_not_replace_the_rollback_version(self):
        refreshed = dict(self.b, graphics={**self.b["graphics"], "driver_version": 99})
        activate_release(self.root, refreshed)
        self.assertEqual(self.current(), refreshed)
        self.assertEqual(read_json(self.root / "previous-build.json"), self.a)

    def test_prewarm_revalidates_catalog_and_checks_gpu_result(self):
        events = []

        def command(arguments, *, env, **kwargs):
            self.assertEqual(Path(arguments[0]).parent, Path(self.a["directory"]))
            self.assertEqual(Path(arguments[2]), self.catalog)
            self.assertIn("rollback-", env["NABBIT_USER_DIR"])
            report = {
                "schema": 1,
                "status": "complete",
                "cache_saved": True,
                "programs": 2,
                "ready": 2,
                "failed": 0,
                "unsupported": 0,
                "pipelines_created": 2,
                "elapsed_ms": 1,
                "spirv_cache_hits": 1,
                "spirv_compiled": 1,
                "pipeline_cache_loaded_bytes": 0,
                "vendor_id": 4318,
                "device_id": 7040,
                "driver_version": 1,
                "api_version": 1,
                "renderer": "a" * 64,
                "pipeline_cache_uuid": "b" * 32,
            }
            atomic_json(arguments[3], report)

        with patch("nabbit_tools.releases.run_command", side_effect=command) as run:
            result = prewarm_release(self.root, self.a, events.append)
            self.assertEqual(result["graphics"]["renderer"], "a" * 64)
            self.assertEqual(events[-1]["status"], "complete")
            run.assert_called_once()
        self.catalog.write_bytes(b"damaged")
        with patch("nabbit_tools.releases.run_command") as run:
            with self.assertRaisesRegex(PreparationError, "catalog is missing or damaged"):
                prewarm_release(self.root, self.a)
            run.assert_not_called()

    def test_external_record_and_unknown_journal_are_rejected(self):
        outside = dict(self.a, directory=str(self.root.parent))
        atomic_json(self.root / "previous-build.json", outside)
        with self.assertRaisesRegex(PreparationError, "outside"):
            rollback_release(self.root)
        atomic_json(self.root / "release-transition.json", {"schema": 9})
        with self.assertRaisesRegex(PreparationError, "invalid"):
            recover_activation(self.root)
        self.assertEqual(self.current(), self.b)

    def test_native_process_inventory_finds_this_interpreter(self):
        self.assertIn(os.getpid(), running_programs(Path(sys._base_executable).parent))


if __name__ == "__main__":
    unittest.main()
