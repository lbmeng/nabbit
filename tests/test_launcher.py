"""Exercise package verification and relocation."""

from pathlib import Path
import shutil
from string import Formatter
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

from nabbit_tools import i18n
from nabbit_tools.bundle import Bundle, PATHS
from nabbit_tools.preparation import atomic_json, file_digest
from nabbit_tools.process import PreparationError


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
            (
                "NabbitLauncher.exe",
                "runtime/toolchain/bin/x86_64-w64-mingw32-clang.exe",
                "runtime/graphics-sdk/graphics-sdk.json",
                "source/CMakeLists.txt",
            )
        )
        files = {}
        for name in names:
            path = self.package / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b"synthetic package input")
            files[name] = {"size": path.stat().st_size, "sha256": file_digest(path)}
        self.manifest = {"schema": 1, "version": "test", "files": files, "paths": PATHS}
        atomic_json(self.package / "bundle.json", self.manifest)
        self.bundle = Bundle(self.package)

    def test_package_relocation_and_unexpected_inputs(self):
        destination = self.root / "搬移 空格"
        shutil.copytree(self.package, destination)
        Bundle(destination).verify()
        (destination / "source/tools/foreign.py").write_bytes(b"unexpected module")
        with self.assertRaisesRegex(PreparationError, "unexpected"):
            Bundle(destination).verify()

    def test_damage_and_inventory_escape_are_rejected(self):
        (self.package / "runtime/ninja.exe").write_bytes(b"damage")
        with self.assertRaisesRegex(PreparationError, "damaged"):
            self.bundle.verify()
        for name in ("../outside", "C:/outside", "source/../outside", "source\\outside"):
            changed = dict(self.manifest, files=dict(self.manifest["files"]))
            changed["files"][name] = {"size": 1, "sha256": "a" * 64}
            atomic_json(self.package / "bundle.json", changed)
            with self.assertRaises(PreparationError):
                Bundle(self.package)


if __name__ == "__main__":
    unittest.main()
