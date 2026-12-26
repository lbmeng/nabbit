"""Exercise the native launcher's locked preparation inputs without networking."""

import json
from pathlib import Path
import re
import unittest
from urllib.parse import urlsplit

ROOT = Path(__file__).resolve().parents[1]
LOCK = json.loads((ROOT / "tools/launcher_dependencies.json").read_text(encoding="utf-8"))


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
