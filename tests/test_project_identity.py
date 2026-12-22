"""Check repository selection for release packaging and offline builds."""

from configparser import ConfigParser
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from nabbit_tools.identity import (
    PROFILE,
    application_id,
    desktop_entry,
    profile_bytes,
    release_profile,
)

ROOT = Path(__file__).resolve().parents[1]


def check_desktop_entry(path, app_id):
    assert path.name == app_id + ".desktop"
    config = ConfigParser(interpolation=None)
    config.optionxform = str
    config.read_string(path.read_text(encoding="utf-8"))
    entry = config["Desktop Entry"]
    assert entry["Icon"] == app_id
    assert entry["StartupWMClass"] == "Nabbit"


class ProjectIdentityTests(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.source = Path(directory.name)
        self.manifest = self.source / PROFILE
        self.original = {}
        self.manifest.write_bytes(profile_bytes(self.original))
        environment = patch.dict(os.environ)
        environment.start()
        self.addCleanup(environment.stop)
        os.environ.pop("GITHUB_REPOSITORY", None)

    def test_actions_overrides_origin_without_editing_the_checkout(self):
        (self.source / ".git").mkdir()
        with patch("subprocess.run", side_effect=AssertionError("unexpected Git lookup")):
            for name in ("Example/new-name", "Other-Owner/project.name"):
                os.environ["GITHUB_REPOSITORY"] = name
                self.assertEqual(release_profile(self.source), dict(self.original, repo=name))
        self.assertEqual(json.loads(self.manifest.read_bytes()), self.original)

    def test_local_origin(self):
        (self.source / ".git").touch()
        with patch("subprocess.run") as git:
            git.return_value.returncode = 0
            for url in (
                "git@github.com:Example/project.git",
                "https://github.com/Example/project/",
                "ssh://git@github.com/Example/project.git",
            ):
                git.return_value.stdout = url + "\n"
                self.assertEqual(release_profile(self.source)["repo"], "Example/project")
            git.return_value.stdout = "https://mirror.invalid/Example/project.git"
            with self.assertRaisesRegex(ValueError, "GITHUB_REPOSITORY"):
                release_profile(self.source)

    def test_desktop_identity_follows_the_owner_across_renames(self):
        for repo, expected in (
            ("Example/project", "io.github.Example.Nabbit"),
            ("Example/renamed", "io.github.Example.Nabbit"),
            ("New-Owner/renamed", "io.github.New-Owner.Nabbit"),
        ):
            with self.subTest(repo=repo):
                os.environ["GITHUB_REPOSITORY"] = repo
                app_id = application_id(release_profile(self.source))
                self.assertEqual(app_id, expected)
                path = self.source / (app_id + ".desktop")
                path.write_bytes(desktop_entry(ROOT, app_id))
                check_desktop_entry(path, expected)

    def test_snapshot_keeps_its_identity_without_git(self):
        os.environ["GITHUB_REPOSITORY"] = "Example/original"
        self.manifest.write_bytes(profile_bytes(release_profile(self.source)))
        os.environ["GITHUB_REPOSITORY"] = "Other/parent"
        with patch("subprocess.run", side_effect=AssertionError("unexpected Git lookup")):
            self.assertEqual(release_profile(self.source)["repo"], "Example/original")
            self.assertEqual(
                application_id(release_profile(self.source)), "io.github.Example.Nabbit"
            )
            del os.environ["GITHUB_REPOSITORY"]
            self.assertEqual(release_profile(self.source)["repo"], "Example/original")

    def test_unknown_or_malformed_repository(self):
        with self.assertRaisesRegex(ValueError, "GITHUB_REPOSITORY"):
            release_profile(self.source)
        for name in (
            "",
            "owner",
            "/project",
            "owner/..",
            "owner/name/more",
            "../game",
            "bad\nowner/name",
        ):
            with self.subTest(name=name), self.assertRaises(ValueError):
                os.environ["GITHUB_REPOSITORY"] = name
                release_profile(self.source)
        for name in (None, "owner/path/name", "owner with spaces/project", "owner/name\n"):
            self.manifest.write_bytes(profile_bytes(dict(self.original, repo=name)))
            with self.subTest(embedded=name), self.assertRaises(ValueError):
                release_profile(self.source)


if __name__ == "__main__":
    unittest.main()
