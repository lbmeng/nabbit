"""Exercise the native launcher's locked preparation inputs without networking."""

import hashlib
import io
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tarfile
import tempfile
import unittest
from unittest.mock import patch
from urllib.parse import urlsplit
import zipfile

from setup_launcher import (
    PreparationError,
    checked_file,
    member,
    shorten_grammar_paths,
    unpack_source,
    unpack_zip,
)
from build_recomplauncher import build as build_recomplauncher
from build_single_launcher import (
    NAMES,
    build_payload,
    inspect_launcher,
    pack,
    runtime_files,
    runtime_key,
)
from nabbit_tools.identity import PROFILE

ROOT = Path(__file__).resolve().parents[1]
LOCK = json.loads((ROOT / "tools/launcher_dependencies.json").read_text(encoding="utf-8"))


class PayloadTests(unittest.TestCase):
    def test_cache_tracks_only_the_target_installer(self):
        for platform in ("windows", "linux"):
            paths = runtime_files(platform)
            self.assertIn("tools/setup_launcher.py", paths)
            self.assertIn(
                "tools/export_graphics_sdk.py"
                if platform == "windows"
                else "tools/nabbit_tools/cache_linux.py",
                paths,
            )
            inventory = {
                "source/" + name: {"sha256": hashlib.sha256((ROOT / name).read_bytes()).hexdigest()}
                for name in paths
            }
            key = runtime_key(platform, inventory, LOCK[platform])
            for name in (
                "cmake/Launcher.cmake",
                "cmake/LauncherCore.cmake",
                "tools/publish_launcher.py",
                "tools/build_recomplauncher.py",
                "tools/prepare_game.py",
                "tools/nabbit_tools/bundle_build.py",
            ):
                inventory["source/" + name] = {"sha256": "f" * 64}
            self.assertEqual(key, runtime_key(platform, inventory, LOCK[platform]))
            pins = {**LOCK[platform], "wheel-cmake": {"sha256": "0" * 64}}
            self.assertNotEqual(key, runtime_key(platform, inventory, pins))
            for name in paths:
                with self.subTest(platform=platform, name=name):
                    changed = {**inventory, "source/" + name: {"sha256": "0" * 64}}
                    self.assertNotEqual(key, runtime_key(platform, changed, LOCK[platform]))

    def windows_payload(self, checkout):
        identity = dict(version="0" * 12, revision="0" * 40)
        paths = list(
            map(
                Path,
                [
                    "tools/prepare_game.py",
                    "CMakeLists.txt",
                    "tools/launcher_dependencies.json",
                    *runtime_files("windows"),
                ],
            )
        )
        for path in paths:
            target = checkout / path
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes((ROOT / path).read_bytes())
        (checkout / "tools/launcher_legacy_runtimes.json").write_text("{}\n", encoding="utf-8")
        (checkout / "docs").mkdir()
        for name in ("launcher.md", "settings.md", "saves.md"):
            (checkout / "docs" / name).write_text("Test guide\n", encoding="utf-8")
        profile = json.loads((ROOT / PROFILE).read_bytes())
        profile.pop("repo", None)
        (checkout / PROFILE).write_text(json.dumps(profile) + "\n", encoding="utf-8")
        with patch("nabbit_tools.bundle_build.source_files", return_value=paths + [Path(PROFILE)]):
            return build_payload(checkout, "windows", identity, b"license", b"MZbackend")

    def test_profile_tracks_the_build_and_rejects_a_different_checkout(self):
        with (
            tempfile.TemporaryDirectory() as temp,
            patch.dict(os.environ, GITHUB_REPOSITORY="Example/renamed"),
            patch("build_recomplauncher.ROOT", Path(temp)),
        ):
            exe = Path(temp) / NAMES["windows"]
            payload = self.windows_payload(Path(temp))
            exe.write_bytes(pack(b"MZbinary", payload))
            with (
                zipfile.ZipFile(io.BytesIO(payload)) as source,
                zipfile.ZipFile(build_recomplauncher(exe)) as release,
            ):
                self.assertEqual(release.read(PROFILE), source.read("source/" + PROFILE))
                self.assertEqual(json.loads(release.read(PROFILE))["repo"], "Example/renamed")
            os.environ["GITHUB_REPOSITORY"] = "Example/another"
            with self.assertRaisesRegex(PreparationError, "different RecompLauncher profiles"):
                build_recomplauncher(exe)

    def test_executable_and_source_integrity(self):
        with (
            tempfile.TemporaryDirectory() as temp,
            patch.dict(os.environ, GITHUB_REPOSITORY="Example/project"),
        ):
            data = pack(b"MZbinary", self.windows_payload(Path(temp)))
            exe = Path(temp) / "Launcher.exe"
            exe.write_bytes(data)
            manifest = inspect_launcher(exe, "windows")
            self.assertEqual(
                manifest["files"]["runtime/nstool.exe"]["sha256"],
                hashlib.sha256(b"MZbackend").hexdigest(),
            )
            self.assertIn("python", manifest["downloads"])
            self.assertNotIn("clang-21", manifest["downloads"])
            with self.assertRaises(PreparationError):
                inspect_launcher(exe, "linux")
            for index in (3, len(data) // 2, len(data) - 1):
                exe.write_bytes(data[:index] + bytes([data[index] ^ 1]) + data[index + 1 :])
                with self.assertRaises(PreparationError):
                    inspect_launcher(exe, "windows")


class InstallTests(unittest.TestCase):
    def test_isolated_setup_imports(self):
        script = ROOT / "tools/setup_launcher.py"
        with tempfile.TemporaryDirectory() as stage:
            result = subprocess.run(
                [sys.executable, "-I", "-S", "-B", "-X", "utf8", script, "--help"],
                cwd=stage,
                capture_output=True,
                timeout=10,
            )
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn(b"downloads", result.stdout)

    def test_windows_grammar_command_uses_short_relative_paths(self):
        with tempfile.TemporaryDirectory() as temp:
            rules = Path(temp) / "离线 CMakeLists.txt"
            rules.write_text('set(GRAMMAR_DIR "${SPIRV_HEADER_INCLUDE_DIR}/spirv/unified1")\n')
            shorten_grammar_paths(rules)
            self.assertIn(
                'RELATIVE_PATH GRAMMAR_DIR "${CMAKE_CURRENT_BINARY_DIR}"', rules.read_text()
            )
            rules.write_text("different grammar rules\n")
            with self.assertRaises(PreparationError):
                shorten_grammar_paths(rules)

    def test_verify_before_unpacking(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp).resolve()
            item = dict(
                size=4, sha256=hashlib.sha256(b"test").hexdigest(), url="https://example.org/input"
            )
            path = root / item["sha256"]
            path.write_bytes(b"test")
            self.assertEqual(checked_file(root, item), path)
            for data in (b"fail", b"truncated"):
                path.write_bytes(data)
                with self.assertRaises(PreparationError):
                    checked_file(root, item)

    def test_reject_escaping_names_and_links(self):
        for name in (
            "../escape",
            "src/../../escape",
            "/abs",
            "C:/abs",
            "src\\file",
            "dir//a",
            "a./b",
        ):
            with self.subTest(name=name), self.assertRaises(PreparationError):
                member(name)
        with tempfile.TemporaryDirectory() as temp:
            archive = Path(temp) / "src"
            with tarfile.open(archive, "w:gz") as tar:
                link = tarfile.TarInfo("source/bad")
                link.type = tarfile.SYMTYPE
                link.linkname = "../escape"
                tar.addfile(link)
            with self.assertRaises(PreparationError):
                unpack_source(archive, archive.parent / "out")
            with zipfile.ZipFile(archive, "w") as package:
                package.writestr("tool/../bad", b"input")
            with self.assertRaises(PreparationError):
                unpack_zip(archive, archive.parent / "out", toolchain=True)

    def test_extract_without_the_upstream_root(self):
        with tempfile.TemporaryDirectory() as temp:
            archive = Path(temp) / "source"
            with tarfile.open(archive, "w:gz") as tar:
                info = tarfile.TarInfo("upstream/src/file")
                info.size = 4
                tar.addfile(info, io.BytesIO(b"test"))
            unpack_source(archive, archive.parent / "out")
            self.assertEqual((archive.parent / "out/src/file").read_bytes(), b"test")


class DownloadTests(unittest.TestCase):
    def test_pinned_official_downloads(self):
        allowed = {
            "archive.ubuntu.com",
            "codeload.github.com",
            "files.pythonhosted.org",
            "github.com",
            "www.python.org",
        }
        self.assertEqual(set(LOCK), {"linux", "windows"})
        for platform in ("windows", "linux"):
            items = LOCK[platform]
            self.assertNotIn("nstool_src", items)
            for name, item in items.items():
                with self.subTest(platform=platform, name=name):
                    url = urlsplit(item["url"])
                    self.assertEqual(url.scheme, "https")
                    self.assertIn(url.netloc, allowed)
                    self.assertFalse(url.query or url.fragment)
                    self.assertRegex(item["sha256"], "^[0-9a-f]{64}$")
                    self.assertTrue(0 < item["size"] < 512 * 1024**2)
            self.assertEqual(
                {k for k in items if k.startswith("wheel-")},
                {
                    "wheel-" + n
                    for n in (
                        "capstone",
                        "lz4",
                        "cffi",
                        "pycparser",
                        "cryptography",
                        "cmake",
                        "ninja",
                    )
                },
            )

    def test_dependency_builds_match_the_sources_used_in_ci(self):
        rules = "\n".join(
            (ROOT / f"cmake/{name}.cmake").read_text()
            for name in ("GraphicsDependencies", "SDLSource", "VulkanHeaders")
        )
        deps = {name for name in LOCK["windows"] if name.startswith("nabbit_")}
        self.assertEqual(
            deps, set(re.findall(r"graphics_source\((\w+)", rules)) | {"nabbit_vulkan_headers"}
        )
        for key in deps:
            for field in ("url", "sha256"):
                self.assertIn(LOCK["windows"][key][field], rules)


if __name__ == "__main__":
    unittest.main()
