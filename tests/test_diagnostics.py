"""Diagnostic exports use allowlisted data, bounded logs and atomic publication."""

import json
from pathlib import Path
import sys
import tempfile
import unittest
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from nabbit_tools.host import GAME
from native_storage import invoke
from link_fixtures import linked_entry
from nabbit_tools.preparation import atomic_json


def export_diagnostics(path, user, workspace, version="unknown", chinese=False):
    return Path(
        invoke(
            "diagnostic",
            user,
            path=str(path),
            workspace=str(workspace),
            version=version,
            chinese=chinese,
        )
    )


class DiagnosticTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(prefix="nabbit-diagnostics-")
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name).resolve()
        self.user, self.workspace = self.root / "用户", self.root / "安装"
        (self.user / "logs").mkdir(parents=True)
        (self.workspace / "logs").mkdir(parents=True)
        self.output = self.root / "诊断 空格.zip"
        self.secret = "c40eddd012345678c40eddd012345678"
        (self.user / "settings.ini").write_text(
            "schema=1\ngame.language=zh-Hans\nwindow.width=1280\n"
            "audio.volume=70\naudio.device=Private device\nprofiles.catalog=Family Name\n"
            "launcher.keys=C:\\Private\\prod.keys\nunknown.secret=" + self.secret + "\n",
            encoding="utf-8",
        )
        (self.user / "logs/nabbit.log").write_text(
            "[vk] device GTX 1080\n[profile] selected Family Name\n"
            "[prepare] keys: C:\\Private\\prod.keys\n[shader] master_key_11 = " + self.secret + "\n"
            "[shader] data " + "a" * 64 + "\nvoid generated_secret_function() {}\n",
            encoding="utf-8",
        )
        for name in (
            "prod.keys",
            "rom/game.nsp",
            "save/progress.bin",
            "screenshots/screen.png",
            "generated/main.c",
        ):
            path = self.user / name
            path.parent.mkdir(exist_ok=True)
            path.write_text("private asset", encoding="utf-8")
        self.task_log = self.workspace / "logs" / ("a" * 32 + "-compile-1.log")
        self.task_log.write_text(
            "FAILED: compile target\nCMake Error: missing compiler\n" + "unrelated\n" * 10,
            encoding="utf-8",
        )
        atomic_json(
            self.workspace / "current-build.json",
            {
                "files": {GAME: {"sha256": "d" * 64}},
                "directory": "C:\\Private\\game",
                "graphics": {
                    "runtime": "C:\\Private",
                    "vendor_id": 4318,
                    "device_id": 7040,
                    "renderer": "e" * 64,
                },
            },
        )
        atomic_json(
            self.workspace / "prepare.json",
            {
                "status": "failed",
                "error": self.secret,
                "stages": {
                    "compile": {"status": "failed", "result": {"secret": self.secret}},
                    "private": {"status": "complete"},
                },
            },
        )

    def test_archive_readme_uses_the_launcher_language(self):
        for lang, heading in (("en", "Nabbit local diagnostics"), ("zh", "Nabbit 本地诊断包")):
            with self.subTest(language=lang):
                export_diagnostics(
                    self.output, self.user, self.workspace, "test", chinese=lang == "zh"
                )
                with zipfile.ZipFile(self.output) as archive:
                    self.assertEqual(
                        archive.read("README.txt").decode("utf-8").splitlines()[0], heading
                    )
                    self.assertEqual(
                        json.loads(archive.read("summary.json"))["launcher_version"], "test"
                    )

    def test_archive_excludes_assets_keys_private_settings_and_code(self):
        self.assertEqual(
            export_diagnostics(self.output, self.user, self.workspace, "123456abcdef"), self.output
        )
        with zipfile.ZipFile(self.output) as archive:
            self.assertEqual(
                set(archive.namelist()),
                {"summary.json", "README.txt", "logs/runtime-0.txt", "logs/preparation-0.txt"},
            )
            summary = json.loads(archive.read("summary.json"))
            contents = "\n".join(archive.read(name).decode("utf-8") for name in archive.namelist())
        self.assertEqual(
            summary["settings"],
            {"game.language": "zh-Hans", "window.width": 1280, "audio.volume": 70},
        )
        self.assertEqual(
            summary["preparation"], {"status": "failed", "stages": {"compile": "failed"}}
        )
        self.assertEqual(summary["release"]["vendor_id"], 4318)
        for private in (
            self.secret,
            "a" * 64,
            "Private",
            "Family Name",
            "private asset",
            "generated_secret",
            "prod.keys",
        ):
            self.assertNotIn(private, contents)
        self.assertIn("GTX 1080", contents)
        self.assertIn("missing compiler", contents)
        self.assertIn("<redacted-", contents)

    def test_large_logs_are_bounded_and_only_five_generations_are_read(self):
        for age in range(1, 8):
            (self.user / "logs" / f"nabbit.log.{age}").write_text(
                "[vk] " + "x" * 2048 + "\n" * 4, encoding="utf-8"
            )
        (self.user / "logs/nabbit.log").write_text(
            "discarded first line\n" + "[vk] recent message\n" * 30000, encoding="utf-8"
        )
        export_diagnostics(self.output, self.user, self.workspace)
        with zipfile.ZipFile(self.output) as archive:
            self.assertEqual(
                len([name for name in archive.namelist() if name.startswith("logs/runtime-")]), 5
            )
            for name in archive.namelist():
                self.assertLessEqual(len(archive.read(name)), 512 * 1025)
            self.assertNotIn(b"discarded", archive.read("logs/runtime-0.txt"))

    def test_unavailable_metadata_does_not_hide_available_runtime_errors(self):
        (self.user / "settings.ini").write_bytes(b"a" * 70000)
        (self.workspace / "prepare.json").write_bytes(b"broken")
        export_diagnostics(self.output, self.user, self.workspace)
        with zipfile.ZipFile(self.output) as archive:
            summary = json.loads(archive.read("summary.json"))
            self.assertIn("settings unavailable", summary["omissions"])
            self.assertIn("preparation unavailable", summary["omissions"])
            self.assertIn("logs/runtime-0.txt", archive.namelist())

    def test_failed_publish_preserves_existing_archive(self):
        # A directory cannot be replaced by the temporary archive
        self.output.mkdir()
        existing = self.output / "existing.txt"
        existing.write_bytes(b"old archive")
        with self.assertRaises(ValueError):
            export_diagnostics(self.output, self.user, self.workspace)
        self.assertEqual(existing.read_bytes(), b"old archive")
        self.assertFalse(list(self.root.glob("*.tmp")))

    def test_reparse_input_is_not_followed_and_output_extension_is_required(self):
        logs = self.user / "logs"
        outside = self.root / "outside"
        logs.rename(outside)
        with linked_entry(logs, outside):
            export_diagnostics(self.output, self.user, self.workspace)
            with zipfile.ZipFile(self.output) as archive:
                self.assertNotIn("logs/runtime-0.txt", archive.namelist())
        with self.assertRaises(ValueError):
            export_diagnostics(self.root / "prod.keys", self.user, self.workspace)


if __name__ == "__main__":
    unittest.main()
