"""Check the package builder against the native launcher's inventory."""

import os
from pathlib import Path
import shutil
import struct
import tempfile
import time
from types import SimpleNamespace
import unittest
from unittest.mock import patch

from archive_launcher import archive_launcher
from nabbit_tools.bundle import APP_ICON, Bundle, PATHS, PROGRAMS
from nabbit_tools.bundle_build import bundle_identity, package_source, stage_source
from nabbit_tools.identity import (
    DESKTOP_TEMPLATE,
    PROFILE,
    application_id,
    profile_bytes,
    release_profile,
)
from test_project_identity import check_desktop_entry
from nabbit_tools.icon import icon_png
from nabbit_tools.preparation import atomic_json, file_digest
from nabbit_tools.process import PreparationError
from test_launcher_bootstrap import wait_for_start


class StartupMarkerTests(unittest.TestCase):
    def test_wait_for_readable_marker(self):
        with tempfile.TemporaryDirectory() as directory:
            marker = Path(directory) / "started.json"
            atomic_json(marker, {"pid": 42})
            attempts = [FileNotFoundError(), PermissionError(), {"pid": 42}]
            with patch("test_launcher_bootstrap.read_json", side_effect=attempts):
                self.assertEqual(wait_for_start(marker, time.monotonic() + 15), {"pid": 42})
            self.assertFalse(marker.exists())

    def test_deadline_and_invalid_json_are_not_ignored(self):
        with tempfile.TemporaryDirectory() as directory:
            marker = Path(directory) / "started.json"
            with patch("test_launcher_bootstrap.read_json", side_effect=PermissionError):
                with self.assertRaises(PermissionError):
                    wait_for_start(marker, 0)
            marker.write_bytes(b"broken")
            with self.assertRaises(PreparationError):
                wait_for_start(marker, 0)


class BundleBuildTests(unittest.TestCase):
    @patch(
        "nabbit_tools.bundle_build.version",
        return_value="abcdef0123456789" * 2 + "12345678 1704067200",
    )
    def test_release_identity_uses_commit_date_and_keeps_the_short_version(self, git):
        revision = git.return_value.split()[0]
        expected = {"version": revision[:12], "revision": revision}
        self.assertEqual(bundle_identity(".", None), expected)
        self.assertEqual(
            bundle_identity(".", "nightly"),
            dict(expected, channel="nightly", release="nightly-20240101-abcdef012345"),
        )
        self.assertEqual(
            bundle_identity(".", "v0.10.2"), dict(expected, channel="stable", release="v0.10.2")
        )
        self.assertEqual(bundle_identity(".", "", True)["version"], "abcdef012345-development")
        for tag in ("v1.0.0", "nightly"):
            with self.assertRaises(PreparationError):
                bundle_identity(".", tag, True)
        for tag in (
            "main",
            "1.0.0",
            "v01.0.0",
            "v1.00.1",
            "v1.0",
            "v1.2.3-rc1",
            "v1.0.0\n",
            "v1.0." + "9" * 60,
        ):
            with self.subTest(tag=tag), self.assertRaises(PreparationError):
                bundle_identity(".", tag)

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
            names.add("runtime/toolchain/sysroot/usr/include/stdlib.h")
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

    def test_unreadable_manifest(self):
        (self.package / "bundle.json").write_text("invalid")
        with self.assertRaises(PreparationError):
            Bundle(self.package)

    def test_download_contains_one_complete_relocatable_package(self):
        output = self.root / "dist"
        path = archive_launcher(self.package, output)
        name = "Nabbit-windows-x86_64" if os.name == "nt" else "Nabbit-linux-x86_64"
        self.assertEqual(path.name, name + (".zip" if os.name == "nt" else ".tar.gz"))
        extracted = self.root / "离线 Nabbit"
        shutil.unpack_archive(path, extracted)
        self.assertEqual(list(extracted.iterdir()), [extracted / name])
        bundle = Bundle(extracted / name)
        self.assertEqual(bundle.manifest, self.manifest)
        bundle.verify()

    def test_archive_rejects_extra_files_and_in_place_output(self):
        with self.assertRaisesRegex(PreparationError, "outside"):
            archive_launcher(self.package, self.package / "dist")
        (self.package / "prod.keys").write_bytes(b"synthetic")
        with self.assertRaisesRegex(PreparationError, "unexpected"):
            archive_launcher(self.package, self.root / "dist")
        self.assertFalse((self.root / "dist").exists())

    def test_package_relocation_and_unexpected_inputs(self):
        destination = self.root / "搬移 空格"
        shutil.copytree(self.package, destination)
        Bundle(destination).verify()
        (destination / "source/tools/foreign.py").write_bytes(b"unexpected module")
        with self.assertRaisesRegex(PreparationError, "unexpected"):
            Bundle(destination).verify()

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


if __name__ == "__main__":
    unittest.main()
