"""Exercise package verification, preparation cancellation and startup gates."""

import json
import os
from pathlib import Path
import shutil
import struct
import sys
from string import Formatter
import tempfile
import unittest
from unittest.mock import patch
from types import SimpleNamespace

from nabbit_tools.host import GAME
from nabbit_tools import i18n
from nabbit_tools.bundle import APP_ICON, Bundle, PATHS, PROGRAMS
from nabbit_tools.bundle_build import package_source, stage_source
from nabbit_tools.identity import (
    DESKTOP_TEMPLATE,
    PROFILE,
    application_id,
    profile_bytes,
    release_profile,
)
from test_project_identity import check_desktop_entry
from nabbit_tools.icon import icon_png
from nabbit_tools.launcher import (
    PrepareJob,
    Settings,
    installed_release,
    launcher_lock,
    open_path,
    start_game,
)
from nabbit_tools.preparation import atomic_json, file_digest, read_json
from nabbit_tools.process import Cancelled, PreparationError
from prepare_game import PRODUCT_FILES, product_inventory


class BundleBuildTests(unittest.TestCase):
    @patch.dict(os.environ, GITHUB_REPOSITORY="Example/renamed")
    def test_staging_uses_the_project_root_and_tracked_sources(self):
        with tempfile.TemporaryDirectory(prefix="nabbit-stage-") as directory:
            args = SimpleNamespace(output=Path(directory) / "package", allow_dirty=False)
            root = Path(__file__).resolve().parents[1]
            icon = APP_ICON.removeprefix("source/")
            paths = (
                f"CMakeLists.txt\0tools/nabbit_tools/bundle_build.py\0{icon}\0docs/launcher.md\0"
                f"{DESKTOP_TEMPLATE.as_posix()}\0"
            ).encode()
            with patch("nabbit_tools.bundle_build.subprocess.run") as git:
                git.return_value.stdout = b" M CMakeLists.txt\n"
                with self.assertRaises(PreparationError):
                    package_source(args)
                git.return_value.stdout = b""
                self.assertEqual(package_source(args), root)
                git.return_value.stdout = paths
                staged = stage_source(args, root)
            self.assertTrue((staged / "runtime").is_dir())
            self.assertTrue((staged / "source/tools/nabbit_tools/bundle_build.py").is_file())
            self.assertEqual(
                (staged / "source" / PROFILE).read_bytes(),
                profile_bytes({"repo": "Example/renamed"}),
            )
            app_id = application_id(release_profile(staged / "source"))
            check_desktop_entry(staged / "source/src/launcher" / (app_id + ".desktop"), app_id)
            self.assertEqual((staged / APP_ICON).read_bytes(), (root / icon).read_bytes())
            self.assertEqual(struct.unpack_from(">II", icon_png(staged / APP_ICON), 16), (256, 256))
            self.assertFalse((staged / "source/docs/launcher.md").exists())


class LauncherLanguageTests(unittest.TestCase):
    def test_linux_message_locale_priority(self):
        for name, expected in (
            ("zh", "zh"),
            ("zh_CN.UTF-8", "zh"),
            ("zh_TW.UTF-8", "zh"),
            ("zh_HK", "zh"),
            ("zh-MO", "zh"),
            ("ZH_sg.UTF-8@variant", "zh"),
            ("zh-Hant", "zh"),
            ("zh-Hans", "zh"),
            ("zhx", "en"),
            ("en_US", "en"),
            ("ja_JP.UTF-8", "en"),
            ("fr", "en"),
            ("POSIX", "en"),
            ("C.UTF-8", "en"),
            ("", "en"),
        ):
            with (
                self.subTest(name=name),
                patch.object(i18n, "os", SimpleNamespace(name="posix", environ={"LANG": name})),
            ):
                self.assertEqual(i18n.system_language(), expected)
        env = {"LANG": "en_US.UTF-8", "LC_MESSAGES": "zh_TW.UTF-8", "LC_ALL": "de_DE.UTF-8"}
        with patch.object(i18n, "os", SimpleNamespace(name="posix", environ=env)):
            self.assertEqual(i18n.system_language(), "en")
            env["LC_ALL"] = ""
            self.assertEqual(i18n.system_language(), "zh")
            del env["LC_MESSAGES"]
            self.assertEqual(i18n.system_language(), "en")
            env.clear()
            self.assertEqual(i18n.system_language(), "en")

    def test_windows_first_display_language_and_fallback(self):
        def preferred(flags, count, names, length):
            self.assertEqual(flags, 8)
            names.value = tag
            return bool(tag)

        api = SimpleNamespace(GetUserPreferredUILanguages=preferred)
        with (
            patch.object(i18n, "os", SimpleNamespace(name="nt", environ={"LANG": "zh_CN"})),
            patch.object(i18n.ctypes, "windll", SimpleNamespace(kernel32=api), create=True),
        ):
            for tag, expected in (("zh-Hant-TW", "zh"), ("zh-CN", "zh"), ("fr-FR\0zh-CN", "en")):
                self.assertEqual(i18n.system_language(), expected)
            tag = ""
            api.GetUserDefaultUILanguage = lambda: 0x0C04
            self.assertEqual(i18n.system_language(), "zh")
            del api.GetUserPreferredUILanguages
            self.assertEqual(i18n.system_language(), "zh")
            api.GetUserDefaultUILanguage = lambda: 0x0411
            self.assertEqual(i18n.system_language(), "en")
            del api.GetUserDefaultUILanguage
            self.assertEqual(i18n.system_language(), "en")

    def test_unreadable_launcher_manifest(self):
        with tempfile.TemporaryDirectory() as root:
            (Path(root) / "bundle.json").write_bytes(b"invalid")
            for lang, message in (
                ("en", "Cannot read the launcher manifest"),
                ("zh", "无法读取启动器的文件清单"),
            ):
                with (
                    patch.object(i18n, "LANGUAGE", lang),
                    self.assertRaisesRegex(PreparationError, message),
                ):
                    Bundle(root)

    def test_catalogs_have_matching_fields_and_an_english_fallback(self):
        def fields(template):
            return sorted(
                (name, spec, conversion)
                for _, name, spec, conversion in Formatter().parse(template)
                if name is not None
            )

        self.assertEqual(i18n.ENGLISH.keys(), i18n.CHINESE.keys())
        for key, text in i18n.ENGLISH.items():
            with self.subTest(key=key):
                self.assertTrue(text and i18n.CHINESE[key])
                self.assertEqual(fields(text), fields(i18n.CHINESE[key]))
        with patch.object(i18n, "LANGUAGE", "zh"), patch.dict(i18n.CHINESE, clear=True):
            self.assertEqual(i18n.tr("select_package"), "Select a base game package and prod.keys")

    def test_progress_labels_cover_preparation_events(self):
        steps = (
            "check-package import configure compile collect-shaders prepare-graphics publish "
            "check-game check-build check-source discover-shaders check-toolchain verify-source "
            "rollback-graphics import-system check-system"
        ).split()
        for lang in ("en", "zh"):
            with patch.object(i18n, "LANGUAGE", lang):
                for step in steps:
                    self.assertNotEqual(i18n.event_label("stage", step), step)
                for status in ("running", "complete", "reused", "failed", "cancelled"):
                    self.assertNotEqual(i18n.event_label("status", status), status)
                self.assertEqual(i18n.event_label("stage", "future-stage"), "future-stage")


@patch.object(i18n, "LANGUAGE", "en")
class LauncherTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(prefix="nabbit-launcher-")
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name).resolve()
        self.package = self.root / "启动器 空格"
        names = {
            value
            for name, value in PATHS.items()
            if name not in {"toolchain", "graphics_sdk", "source_root"}
        }
        names.update(
            PROGRAMS, (APP_ICON, "runtime/graphics-sdk/graphics-sdk.json", "source/CMakeLists.txt")
        )
        if os.name != "nt":
            names.update(
                (
                    "runtime/tcltk/tcl8.6/init.tcl",
                    "runtime/tcltk/tk8.6/tk.tcl",
                    "runtime/toolchain/sysroot/usr/include/stdlib.h",
                )
            )
        files = {}
        for name in names:
            path = self.package / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b"synthetic package input")
            if name in PROGRAMS:
                path.chmod(0o755)
            files[name] = {"size": path.stat().st_size, "sha256": file_digest(path)}
        self.manifest = {"schema": 1, "version": "test", "files": files, "paths": PATHS}
        atomic_json(self.package / "bundle.json", self.manifest)
        self.bundle = Bundle(self.package)
        self.workspace = self.root / "安装 空格"
        self.release = self.workspace / "releases/test"
        for name in (*PRODUCT_FILES, "licenses/test.txt"):
            path = self.release / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b"synthetic game input")
        (self.release / GAME).chmod(0o755)
        (self.workspace / "runtime").mkdir()
        self.active = {
            "schema": 1,
            "directory": str(self.release),
            "files": product_inventory(self.release),
            "graphics_prepared": True,
            "graphics": {"runtime": str(self.workspace / "runtime")},
        }
        atomic_json(self.workspace / "current-build.json", self.active)
        self.events = []

    def job(self):
        return PrepareJob(
            self.bundle, self.workspace, {"schema": 1, "game": "synthetic"}, self.events.append
        )

    def run_job(self, action):
        with (
            patch("nabbit_tools.launcher.check_space"),
            patch("nabbit_tools.launcher.run_command", action),
        ):
            self.job().run()

    def event(self, **kwargs):
        return json.dumps(dict(protocol=1, run_id="a" * 32, **kwargs)) + "\n"

    def test_package_relocation_and_unexpected_inputs(self):
        destination = self.root / "搬移 空格"
        shutil.copytree(self.package, destination)
        Bundle(destination).verify()
        (destination / "source/tools/foreign.py").write_bytes(b"unexpected module")
        with self.assertRaisesRegex(PreparationError, "unexpected"):
            Bundle(destination).verify()

    def test_single_launcher_per_user_directory(self):
        with patch.dict(os.environ, NABBIT_USER_DIR=str(self.root / "玩家")):
            with launcher_lock():
                with self.assertRaises(PreparationError):
                    launcher_lock()
                with (
                    patch.dict(os.environ, NABBIT_USER_DIR=str(self.root / "玩家2")),
                    launcher_lock(),
                ):
                    pass
            with launcher_lock():
                pass

    def test_desktop_opener_preserves_path_as_one_argument(self):
        path = self.root / "准备日志 & 游戏.log"
        if os.name == "nt":
            with patch("os.startfile") as launch:
                open_path(path)
                launch.assert_called_once_with(path)
        else:
            with patch("nabbit_tools.launcher.subprocess.Popen") as launch:
                open_path(path)
                launch.assert_called_once_with(["xdg-open", str(path)], start_new_session=True)

    @unittest.skipIf(os.name == "nt", "Unix execute permission")
    def test_detect_archive_that_lost_execute_permissions(self):
        self.bundle.paths["ninja"].chmod(0o644)
        with self.assertRaisesRegex(PreparationError, "executable"):
            self.bundle.verify()

    def test_damage_and_inventory_escape_are_rejected(self):
        self.bundle.paths["ninja"].write_bytes(b"damage")
        with self.assertRaisesRegex(PreparationError, "damaged"):
            self.bundle.verify()
        for name in ("../outside", "C:/outside", "source/../outside", "source\\outside"):
            changed = dict(self.manifest, files=dict(self.manifest["files"]))
            changed["files"][name] = {"size": 1, "sha256": "a" * 64}
            atomic_json(self.package / "bundle.json", changed)
            with self.assertRaises(PreparationError):
                Bundle(self.package)

    def test_start_uses_verified_native_binary_and_runtime(self):
        with (
            patch("nabbit_tools.launcher.subprocess.Popen") as launch,
            patch.dict(os.environ, NABBIT_USER_DIR=str(self.root / "玩家")),
        ):
            start_game(self.workspace)
            self.assertEqual(launch.call_args.args[0], [str(self.release / GAME)])
            self.assertEqual(launch.call_args.kwargs["cwd"], str(self.workspace / "runtime"))
            self.assertEqual(
                launch.call_args.kwargs["env"]["NABBIT_USER_DIR"], str(self.root / "玩家")
            )

    @unittest.skipIf(os.name == "nt", "Unix execute permission")
    def test_start_rejects_lost_execute_permission(self):
        (self.release / GAME).chmod(0o644)
        with self.assertRaisesRegex(PreparationError, "executable"):
            start_game(self.workspace)

    @unittest.skipUnless(sys.platform == "linux", "Linux terminal sessions")
    def test_game_does_not_share_the_launchers_controlling_terminal(self):
        (self.release / GAME).write_text("#!/bin/sh\nexec /bin/sleep 30\n", encoding="ascii")
        self.active["files"] = product_inventory(self.release)
        atomic_json(self.workspace / "current-build.json", self.active)
        with start_game(self.workspace) as child:
            try:
                self.assertEqual(os.getsid(child.pid), child.pid)
            finally:
                child.terminate()

    def test_moved_installation_accepts_relative_and_legacy_records(self):
        moved = self.workspace.rename(self.root / "moved installation")
        expected = moved / "releases" / self.release.name
        self.assertEqual(Path(installed_release(moved, verify=True)["directory"]), expected)
        self.active["directory"] = "releases/" + self.release.name
        self.active["graphics"]["runtime"] = "runtime"
        atomic_json(moved / "current-build.json", self.active)
        self.assertEqual(Path(installed_release(moved, verify=True)["directory"]), expected)

    def test_startup_rejects_damage_and_unprepared_release(self):
        self.assertEqual(installed_release(self.workspace, verify=True), self.active)
        (self.release / "generated/main.bin").write_bytes(b"broken")
        with self.assertRaisesRegex(PreparationError, "damaged"):
            installed_release(self.workspace, verify=True)
        self.active["graphics_prepared"] = False
        atomic_json(self.workspace / "current-build.json", self.active)
        with self.assertRaisesRegex(PreparationError, "complete"):
            installed_release(self.workspace)

    def test_optional_firmware_uses_the_bundled_extractor_for_both_game_sources(self):
        for choice in ({"game": self.root / "imported"}, {"source": self.root / "game.nsp"}):
            request = self.bundle.request(
                **choice, firmware=self.root / "firmware", keys=self.root / "prod.keys"
            )
            self.assertEqual(request["nstool"], str(self.bundle.paths["nstool"]))
            self.assertEqual(request["firmware"], str(self.root / "firmware"))
        with self.assertRaisesRegex(PreparationError, "prod.keys"):
            self.bundle.request(game=self.root / "game", firmware=self.root / "firmware")

    def test_startup_rejects_external_release_and_supports_cancellation(self):
        with self.assertRaises(Cancelled):
            installed_release(
                self.workspace, verify=True, check=lambda: (_ for _ in ()).throw(Cancelled())
            )
        self.active["directory"] = str(self.root)
        atomic_json(self.workspace / "current-build.json", self.active)
        with self.assertRaisesRegex(PreparationError, "outside"):
            installed_release(self.workspace)

    def test_fragmented_progress_requires_completion(self):
        def command(*args, output, **kwargs):
            text = self.event(type="task", status="complete")
            for character in text:
                output(character)

        self.run_job(command)
        self.assertEqual(self.events[-1]["status"], "complete")
        self.run_job(lambda *args, **kwargs: None)
        self.assertEqual(self.events[-1]["status"], "failed")

    def test_invalid_protocol_does_not_activate(self):
        for text in ('{"protocol":2}\n', "not JSON\n", self.event(type="task", run="ignored")[:-1]):
            self.run_job(lambda *args, output, **kwargs: output(text))
            self.assertEqual(self.events[-1]["status"], "failed")
            self.assertEqual(read_json(self.workspace / "current-build.json"), self.active)

    def test_cancel_requests_the_running_task_only_once(self):
        job = self.job()

        def command(*args, output, cancelled, **kwargs):
            output(self.event(type="task", status="running"))
            job.cancel()
            self.assertFalse(cancelled())
            cancel = self.workspace / "cancel.json"
            self.assertEqual(read_json(cancel), {"run_id": "a" * 32})
            original = cancel.stat().st_mtime_ns
            self.assertFalse(cancelled())
            self.assertEqual(cancel.stat().st_mtime_ns, original)
            raise Cancelled("Preparation cancelled")

        with (
            patch("nabbit_tools.launcher.check_space"),
            patch("nabbit_tools.launcher.run_command", command),
        ):
            job.run()
        self.assertEqual(self.events[-1]["status"], "cancelled")

    def test_cancel_before_verification_does_not_start_worker(self):
        job = self.job()
        job.cancel()
        with patch("nabbit_tools.launcher.run_command") as command:
            job.run()
            command.assert_not_called()
        self.assertEqual(self.events[-1]["status"], "cancelled")

    def test_package_request_keeps_keys_out_of_manifest(self):
        request = self.bundle.request(source=self.root / "game.nsp", keys=self.root / "prod.keys")
        self.assertEqual(request["graphics_sdk"], str(self.package / "runtime/graphics-sdk"))
        self.assertNotIn("keys", self.bundle.manifest)
        with self.assertRaises(PreparationError):
            self.bundle.request(game=self.root, keys=self.root)

    def test_native_settings_api_preserves_unrelated_keys(self):
        library = os.environ.get("NABBIT_TEST_CONFIG")
        if not library:
            self.skipTest("Native settings library was not supplied")
        with patch.dict(os.environ, NABBIT_USER_DIR=str(self.root / "用户 设置")):
            settings = Settings(SimpleNamespace(verify_file=lambda name: library))
            self.assertEqual(settings.get("game.language", "auto"), "auto")
            settings.set("game.language", "zh-Hans")
            settings.set("launcher.install", str(self.workspace))
            self.assertEqual(settings.get("game.language"), "zh-Hans")
            self.assertEqual(settings.get("launcher.install"), str(self.workspace))
            with self.assertRaises(OSError):
                settings.set("launcher.install", "invalid\nvalue")
            self.assertEqual(settings.get("launcher.install"), str(self.workspace))


if __name__ == "__main__":
    unittest.main()
