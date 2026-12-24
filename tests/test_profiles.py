"""Check native profile persistence, validation and concurrent edits."""

from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import sys
import tempfile
import time
import unittest
from unittest.mock import patch

from native_profiles import DEFAULT_PROFILE, Profiles, Settings

LIBRARY = str(Path(sys.argv.pop(1)).resolve())


class ProfileTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(prefix="nabbit-profile-")
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name) / "档案 空格"
        environment = patch.dict(os.environ, NABBIT_USER_DIR=str(self.root))
        environment.start()
        self.addCleanup(environment.stop)
        self.settings = Settings(LIBRARY)
        self.profiles = Profiles(self.settings)

    def test_native_settings_api_preserves_unrelated_keys(self):
        self.assertEqual(self.settings.get("game.language", "auto"), "auto")
        self.settings.set("game.language", "zh-Hans")
        location = str(self.root / "安装 游戏")
        self.settings.set("launcher.install", location)
        self.assertEqual(self.settings.get("game.language"), "zh-Hans")
        self.assertEqual(self.settings.get("launcher.install"), location)
        with self.assertRaises(OSError):
            self.settings.set("launcher.install", "invalid\nvalue")
        self.assertEqual(self.settings.get("launcher.install"), location)

    def test_legacy_identity_and_independent_selection(self):
        self.assertEqual(
            self.profiles.read(),
            {"profiles": [{"id": DEFAULT_PROFILE, "name": "Player"}], "active": DEFAULT_PROFILE},
        )
        self.settings.set("game.language", "zh-Hans")
        self.profiles.create("玩家二")
        saved = self.profiles.read()
        second = saved["active"]
        self.assertNotEqual(second, DEFAULT_PROFILE)
        self.profiles.rename(second, "家人 🎮")
        self.profiles.select(DEFAULT_PROFILE)
        self.assertEqual(self.profiles.read()["active"], DEFAULT_PROFILE)
        self.profiles.select(second)
        reopened = Profiles(Settings(LIBRARY)).read()
        self.assertEqual(reopened["profiles"][1], {"id": second, "name": "家人 🎮"})
        self.assertEqual(reopened["active"], second)
        self.assertEqual(self.settings.get("game.language"), "zh-Hans")

    def test_invalid_edits_leave_catalog_unchanged(self):
        self.profiles.rename(DEFAULT_PROFILE, "默认玩家")
        original = (self.root / "settings.ini").read_bytes()
        for name in ("", " ", "a\nb", "a" * 32, "玩家" * 6, " 玩家", "玩家 "):
            with self.assertRaises(OSError):
                self.profiles.create(name)
        for identity in ("0" * 32, "../outside", "f" * 32):
            with self.assertRaises(OSError):
                self.profiles.select(identity)
        self.assertEqual((self.root / "settings.ini").read_bytes(), original)

    def test_create_while_reading_previous_settings(self):
        self.settings.set("game.language", "ja")
        path = self.root / "settings.ini"
        previous = path.read_bytes()
        with ThreadPoolExecutor(max_workers=1) as pool:
            with path.open("rb") as reader:
                create = pool.submit(self.profiles.create, "Second")
                if os.name == "nt":
                    # Keep the reader open through the first replacement attempt
                    deadline = time.monotonic() + 5
                    while not create.done() and not any(self.root.glob("settings.ini.*.tmp")):
                        self.assertLess(time.monotonic(), deadline)
                        time.sleep(0.005)
                    time.sleep(0.03)
                else:
                    create.result(timeout=5)
                self.assertEqual(reader.read(), previous)
            create.result(timeout=5)
        self.assertEqual(
            [p["name"] for p in self.profiles.read()["profiles"]], ["Player", "Second"]
        )
        self.assertEqual(self.settings.get("game.language"), "ja")
        self.assertFalse(list(self.root.glob("*.tmp")))

    def test_concurrent_creates_preserve_all_profiles(self):
        with ThreadPoolExecutor(max_workers=7) as pool:
            list(pool.map(self.profiles.create, [f"Player {i}" for i in range(7)]))
        entries = self.profiles.read()["profiles"]
        self.assertEqual(len(entries), 8)
        self.assertEqual(len({entry["id"] for entry in entries}), 8)
        self.assertEqual(
            {entry["name"] for entry in entries[1:]}, {f"Player {i}" for i in range(7)}
        )
        with self.assertRaises(OSError):
            self.profiles.create("Overflow")
        self.assertEqual(self.profiles.read()["profiles"], entries)

    def test_damaged_or_future_catalog_is_not_replaced(self):
        for catalog in (
            "",
            "2:0:future",
            f"1:1:{DEFAULT_PROFILE}/41",
            f"1:0:{DEFAULT_PROFILE}/00",
            f"1:0:{DEFAULT_PROFILE}/ff",
            f"1:0:{DEFAULT_PROFILE}/41,",
            f"1:0:{DEFAULT_PROFILE}/41,{DEFAULT_PROFILE}/42",
            "1:0:" + "1" * 32 + "/41",
        ):
            self.settings.set("profiles.catalog", catalog)
            with self.assertRaises(OSError):
                self.profiles.read()
            with self.assertRaises(OSError):
                self.profiles.create("Recovery")
            self.assertEqual(self.settings.get("profiles.catalog"), catalog)


if __name__ == "__main__":
    unittest.main()
