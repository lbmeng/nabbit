"""Exercise the launcher dialog with isolated profiles and synthetic saves."""

import gc
import os
from pathlib import Path
import sys
import tempfile
import time
import tkinter as tk
from types import SimpleNamespace
import unittest
import zipfile
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from nabbit_tools import i18n
from launcher import Launcher
from nabbit_tools.bundle import APP_ICON
from nabbit_tools.host import CONFIG_LIBRARY, GAME
from nabbit_tools.icon import icon_png
from nabbit_tools.preparation import atomic_json
from nabbit_tools.profiles import DEFAULT_PROFILE
from nabbit_tools.saves import Saves
from nabbit_tools.process import Cancelled

LIBRARY = str(Path(sys.argv.pop(1)).resolve())


class LauncherFixture(unittest.TestCase):
    language = None

    def setUp(self):
        if self.language:
            language = patch.object(i18n, "LANGUAGE", self.language)
            language.start()
            self.addCleanup(language.stop)
        temporary = tempfile.TemporaryDirectory(prefix="nabbit-profile-ui-")
        self.addCleanup(temporary.cleanup)
        self.user = Path(temporary.name)
        environment = patch.dict(os.environ, NABBIT_USER_DIR=str(self.user))
        environment.start()
        self.addCleanup(environment.stop)
        self.root = tk.Tk()
        self.root.withdraw()
        self.addCleanup(self.destroy_ui)
        icon = Path(__file__).resolve().parents[1] / Path(APP_ICON).relative_to("source")
        files = {CONFIG_LIBRARY: LIBRARY, APP_ICON: icon}
        self.app = Launcher(self.root, SimpleNamespace(verify_file=files.__getitem__))
        self.errors = []
        self.app.error = self.errors.append
        self.app.manage_profiles()
        self.dialog = self.app.profile_dialog
        self.dialog.root.withdraw()

    def destroy_ui(self):
        for callback in self.root.tk.call("after", "info"):
            self.root.after_cancel(callback)
        self.root.destroy()
        self.dialog = self.app = self.root = None
        # Collect Tk reference cycles on their owning thread before another worker starts
        gc.collect()

    def finish(self):
        deadline = time.monotonic() + 10
        while self.app.busy and time.monotonic() < deadline:
            self.root.update()
            time.sleep(0.01)
        self.assertFalse(self.app.busy)
        self.assertFalse(self.dialog.busy)
        self.assertEqual(str(self.dialog.choice["state"]), "readonly")


class EnglishLauncherTests(LauncherFixture):
    language = "en"
    start_label = "Start Game"
    default_label = "System default"
    open_title = "Open File"
    directory_title = "Choose Folder"
    keys_label = "Switch keys"
    export_title = "Export Save"
    profile_title = "Profiles and Saves"
    toolchain = "Checking the toolchain"
    source_check = "Verifying source files"
    empty_save = "This profile has no committed save yet."
    stage_label = "Compiling the game: In progress"

    def test_game_preference_does_not_change_the_interface(self):
        self.assertEqual(self.app.play_button["text"], self.start_label)
        self.assertEqual(self.dialog.root.title(), self.profile_title)
        self.assertEqual(self.app.language.get(), self.default_label)
        self.assertIsNone(self.app.settings.get("game.language", None))
        for index, code in ((2, "zh-Hant"), (3, "en-US"), (0, "auto")):
            self.app.language.current(index)
            self.app.save_language()
            self.assertEqual(self.app.settings.get("game.language"), code)
            self.assertEqual(self.app.play_button["text"], self.start_label)
        self.dialog.backup()
        self.finish()
        self.assertEqual([str(error) for error in self.errors], [self.empty_save])

    def test_file_dialogs_use_translated_titles_and_filters(self):
        with patch("launcher.filedialog.askopenfilename", return_value="") as select:
            self.app.browse("keys", False)
            self.assertEqual(select.call_args.kwargs["title"], self.open_title)
            self.assertEqual(select.call_args.kwargs["filetypes"][0], (self.keys_label, "*.keys"))
        with patch("launcher.filedialog.askdirectory", return_value="") as directory:
            self.app.browse("install", True)
            self.assertEqual(directory.call_args.kwargs["title"], self.directory_title)
        with patch("nabbit_tools.profile_ui.filedialog.asksaveasfilename", return_value="") as save:
            self.dialog.export()
            self.assertEqual(save.call_args.kwargs["title"], self.export_title)
        self.assertFalse(self.app.busy)

    def test_name_prompt_accepts_literal_user_text(self):
        def accept(dialog):
            self.assertEqual(dialog.title(), i18n.tr("profile_name"))
            dialog.ok()

        with patch("nabbit_tools.profile_ui.ProfileNameDialog.wait_window", side_effect=accept):
            self.assertEqual(self.dialog.name("玩家 {name}"), "玩家 {name}")
        with patch(
            "nabbit_tools.profile_ui.ProfileNameDialog.wait_window",
            side_effect=lambda dialog: dialog.cancel(),
        ):
            self.assertIsNone(self.dialog.name("Player"))

    def test_progress_uses_local_labels_and_keeps_tool_output(self):
        self.app.events.put(dict(type="stage", stage="compile", status="running"))
        self.app.drain()
        self.assertEqual(self.app.status.get(), self.stage_label)
        self.assertIn(self.stage_label, self.app.detail.get("1.0", "end"))
        for stage, label in (
            ("check-toolchain", self.toolchain),
            ("verify-source", self.source_check),
        ):
            self.app.events.put(dict(type="progress", operation=stage, completed=1, total=4))
            self.app.drain()
            self.assertIn(label, self.app.status.get())
            self.assertIn("1 / 4", self.app.status.get())
            self.assertEqual(float(self.app.progress["value"]), 25)
        self.app.events.put(dict(type="output", text="test {raw} 日志\n"))
        self.app.drain()
        self.assertIn("test {raw} 日志\n", self.app.detail.get("1.0", "end"))

    def test_small_window_keeps_progress_and_log_visible(self):
        self.root.deiconify()
        for width, height, mode in (
            (920, 640, "package"),
            (920, 640, "game"),
            (920, 900, "game"),
            (820, 620, "package"),
        ):
            with self.subTest(height=height, mode=mode):
                self.app.mode.set(mode)
                self.app.update_mode()
                self.root.geometry(f"{width}x{height}")
                self.root.update()
                for key in ("source", "update", "game"):
                    entry = self.app.values[key + "_widgets"][0]
                    self.assertEqual(entry.winfo_ismapped(), (key == "game") == (mode == "game"))
                for widget in (self.app.play_button, self.app.progress, self.app.detail):
                    self.assertTrue(widget.winfo_ismapped(), widget)
                    bottom = widget.winfo_rooty() + widget.winfo_height()
                    self.assertLessEqual(bottom, self.root.winfo_rooty() + self.root.winfo_height())
                for widget in (
                    self.app.prepare_button,
                    self.app.cancel_button,
                    self.app.play_button,
                    self.app.profile_button,
                    self.app.rollback_button,
                    self.app.diagnostic_button,
                ):
                    self.assertTrue(widget.winfo_ismapped(), widget)
                    self.assertGreaterEqual(
                        widget.winfo_width(), widget.winfo_reqwidth(), widget["text"]
                    )
                line = self.root.tk.call("font", "metrics", self.app.detail["font"], "-linespace")
                self.assertGreaterEqual(self.app.detail.winfo_height(), 2 * int(line))


class ChineseLauncherTests(EnglishLauncherTests):
    language = "zh"
    start_label = "开始游戏"
    default_label = "跟随系统"
    open_title = "选择文件"
    directory_title = "选择目录"
    keys_label = "Switch 密钥"
    export_title = "导出存档"
    profile_title = "档案与存档"
    toolchain = "校验编译工具链"
    source_check = "复核编译输入"
    empty_save = "此档案还没有已提交的存档。"
    stage_label = "编译游戏：进行中"


class ProfileUiTests(LauncherFixture):
    def test_large_icon_has_a_transparent_background(self):
        data = icon_png(self.app.bundle.verify_file(APP_ICON))
        image = tk.PhotoImage(master=self.root, data=data)
        self.assertEqual((image.width(), image.height()), (256, 256))
        for x, y in ((0, 0), (255, 0), (0, 255), (255, 255)):
            self.assertTrue(image.transparency_get(x, y))
        self.assertFalse(image.transparency_get(128, 128))

    def test_create_rename_select_and_show_current_profile(self):
        self.dialog.name = lambda initial="": "第二位玩家"
        self.dialog.create()
        self.assertEqual(len(self.dialog.entries), 2)
        self.assertIn("第二位玩家", self.app.profile_name.get())
        self.dialog.name = lambda initial="": "家人"
        self.dialog.rename()
        self.assertIn("家人", self.dialog.choice.get())
        self.dialog.choice.current(0)
        self.dialog.select()
        self.assertEqual(self.app.profiles.read()["active"], DEFAULT_PROFILE)
        self.assertIn("Player", self.app.profile_name.get())

    def test_async_backup_export_and_restore(self):
        store = Saves(self.user, DEFAULT_PROFILE)
        generation = store.root / "gen-0000000000000001"
        generation.mkdir(parents=True)
        (generation / "rp_savedata.dat").write_bytes(b"synthetic progress")
        (store.root / "current").write_text(generation.name)
        self.dialog.backup()
        self.assertTrue(self.dialog.busy)
        self.dialog.close()
        self.assertTrue(self.dialog.root.winfo_exists())
        self.finish()
        self.assertEqual(len(list(store.backups.glob("*.zip"))), 1)
        export = self.user / "export.zip"
        with patch(
            "nabbit_tools.profile_ui.filedialog.asksaveasfilename", return_value=str(export)
        ):
            self.dialog.export()
        self.finish()
        self.assertTrue(export.is_file())
        with patch("nabbit_tools.profile_ui.messagebox.askyesno", return_value=True):
            self.dialog.restore(export)
        self.finish()
        self.assertEqual((store.root / "current").read_text(), "gen-0000000000000002")
        self.assertFalse(self.errors)

    def test_failed_operation_restores_controls(self):
        self.dialog.backup()
        self.finish()
        self.assertEqual(len(self.errors), 1)
        self.assertEqual(self.dialog.note.get(), i18n.tr("save_error"))

    def test_editing_the_install_path_refreshes_the_release_buttons(self):
        workspace = (self.user / "已有 安装").resolve()
        release = workspace / "releases/test"
        release.mkdir(parents=True)
        (release / GAME).touch(mode=0o755)
        (workspace / "runtime").mkdir()
        record = {
            "schema": 1,
            "directory": str(release),
            "files": {},
            "graphics_prepared": True,
            "graphics": {"runtime": str(workspace / "runtime")},
        }
        for name in ("current-build.json", "previous-build.json"):
            atomic_json(workspace / name, record)
        entry = self.app.values["install_widgets"][0]
        entry.delete(0, "end")
        entry.insert(0, str(workspace))
        deadline = time.monotonic() + 2
        while self.app.play_button.instate(["disabled"]) and time.monotonic() < deadline:
            self.root.update()
            time.sleep(0.01)
        self.assertFalse(self.app.play_button.instate(["disabled"]))
        self.assertFalse(self.app.rollback_button.instate(["disabled"]))
        entry.delete(0, "end")
        self.assertTrue(self.app.play_button.instate(["disabled"]))
        self.assertTrue(self.app.rollback_button.instate(["disabled"]))
        self.assertNotEqual(self.app.status.get(), i18n.tr("ready"))

    def test_only_a_successful_launch_remembers_an_existing_installation(self):
        original = str(self.user / "old")
        selected = (self.user / "已准备 游戏").resolve()
        self.app.settings.set("launcher.install", original)
        with (
            patch("launcher.filedialog.askdirectory", return_value=str(selected)),
            patch("launcher.installed_release", return_value={}),
        ):
            self.app.browse("install", True)
            self.assertEqual(str(self.app.play_button["state"]), "normal")
            self.assertEqual(self.app.settings.get("launcher.install"), original)
            with patch("launcher.start_game", side_effect=OSError("damaged")):
                self.app.play()
                self.finish()
            self.assertIsNone(self.app.game)
            self.assertEqual(self.app.settings.get("launcher.install"), original)
            game = SimpleNamespace(poll=lambda: None)
            with patch("launcher.start_game", return_value=game) as start:
                self.app.play()
                self.finish()
            start.assert_called_once_with(selected)
            self.assertIs(self.app.game, game)
            self.assertEqual(self.app.settings.get("launcher.install"), str(selected))
            self.assertEqual(str(self.app.play_button["state"]), "disabled")

    def test_install_setting_failure_does_not_lose_the_running_game(self):
        game = SimpleNamespace(poll=lambda: None)
        with (
            patch("launcher.start_game", return_value=game),
            patch.object(self.app.settings, "set", side_effect=OSError("disk full")),
        ):
            self.app.play()
            self.finish()
        self.assertIs(self.app.game, game)
        self.assertEqual(self.app.status.get(), i18n.tr("started"))
        self.assertIn("disk full", self.app.detail.get("1.0", "end"))

    def test_rollback_runs_off_the_ui_thread_and_restores_controls(self):
        with patch("launcher.rollback_release", return_value={}) as rollback:
            self.app.rollback()
            self.finish()
            rollback.assert_called_once()
        self.assertEqual(self.app.status.get(), i18n.tr("rolled_back"))
        self.assertIsNone(self.app.operation_cancel)
        self.assertFalse(self.errors)

    def test_diagnostic_export_uses_the_background_operation(self):
        destination = self.user / "diagnostics.zip"
        with patch("launcher.filedialog.asksaveasfilename", return_value=str(destination)):
            self.app.diagnostics()
            self.finish()
        with zipfile.ZipFile(destination) as archive:
            self.assertIn("summary.json", archive.namelist())
        self.assertEqual(self.app.status.get(), i18n.tr("diagnostics_saved", path=destination))
        self.assertFalse(self.errors)

    def test_imported_game_enables_keys_when_optional_firmware_is_selected(self):
        self.app.mode.set("game")
        self.app.update_mode()
        key_entry = self.app.values["keys_widgets"][0]
        self.assertEqual(str(key_entry["state"]), "disabled")
        self.app.values["firmware"].set(str(self.user / "firmware"))
        self.assertEqual(str(key_entry["state"]), "normal")
        self.app.set_busy(True)
        self.assertEqual(str(key_entry["state"]), "disabled")
        self.app.set_busy(False)
        self.assertEqual(str(key_entry["state"]), "normal")
        self.app.values["firmware"].set("")
        self.assertEqual(str(key_entry["state"]), "disabled")

    def test_cancelled_rollback_preserves_the_ready_state_without_error_dialog(self):
        def rollback(workspace, notify, cancelled):
            deadline = time.monotonic() + 5
            while not cancelled() and time.monotonic() < deadline:
                time.sleep(0.01)
            raise Cancelled("cancelled")

        with patch("launcher.rollback_release", side_effect=rollback):
            self.app.rollback()
            self.app.cancel()
            self.finish()
        self.assertEqual(
            self.app.status.get(),
            i18n.tr("operation_cancelled", operation=i18n.tr("rollback_action")),
        )
        self.assertFalse(self.errors)
        self.dialog.close()
        self.assertIsNone(self.app.profile_dialog)


if __name__ == "__main__":
    unittest.main()
