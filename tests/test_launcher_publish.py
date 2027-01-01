"""Exercise the launcher publishing protocol without a token or network access."""

import hashlib
import io
import json
import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import zipfile
from urllib.parse import parse_qs, urlsplit

from build_recomplauncher import PACKAGES
from build_single_launcher import NAMES, pack
from nabbit_tools.process import PreparationError
import publish_launcher as publisher


REVISION = "0123456789abcdef" * 2 + "01234567"
STABLE = dict(channel="stable", release="v1.2.3", revision=REVISION, version=REVISION[:12])
NIGHTLY = dict(STABLE, channel="nightly", release="nightly-20240101-0123456789ab")


class NightlyTests(unittest.TestCase):
    @staticmethod
    def nightly(index):
        revision = f"{index:012x}" + "a" * 28
        return dict(
            id=index,
            draft=False,
            prerelease=True,
            author={"login": "github-actions[bot]"},
            tag_name=f"nightly-20240101-{revision[:12]}",
            target_commitish=revision,
            published_at=f"2024-01-01T00:00:{index:02}Z",
            body=publisher.marker(revision),
        )

    def setUp(self):
        self.entries = [self.nightly(i) for i in range(1, 14)]
        self.deleted = []
        self.pages = []
        self.moved = set()
        self.promoted = set()
        mock = patch.object(publisher, "api", side_effect=self.api)
        self.addCleanup(mock.stop)
        mock.start()

    def api(self, method, path):
        if method == "DELETE":
            self.deleted.append(path)
        elif path.startswith("releases?"):
            page = int(parse_qs(urlsplit(path).query)["page"][0])
            self.pages.append(page)
            return self.entries[100 * (page - 1) : 100 * page]
        elif path.startswith("releases/"):
            release = next(r for r in self.entries if r["id"] == int(path.split("/")[-1]))
            return dict(release, prerelease=release["id"] not in self.promoted)
        elif path.startswith("git/matching-refs/tags/"):
            tag = path.split("/")[-1]
            sha = next(r["target_commitish"] for r in self.entries if r["tag_name"] == tag)
            target = {"type": "commit", "sha": "moved" if tag in self.moved else sha}
            return [{"ref": "refs/tags/" + tag, "object": target}]
        else:
            self.fail((method, path))

    def check_nightly(self, revision):
        with (
            patch.dict(os.environ, GITHUB_SHA=revision),
            patch("sys.argv", ["publish_launcher.py", "--check-nightly"]),
            patch("sys.stdout", new_callable=io.StringIO) as output,
        ):
            publisher.main()
        self.assertFalse(self.deleted)
        return output.getvalue()

    def test_first_nightly_ignores_drafts_stable_and_manual_releases(self):
        self.entries = [
            dict(self.nightly(1), draft=True),
            dict(self.nightly(2), prerelease=False),
            dict(self.nightly(3), author={"login": "user"}),
        ]
        self.assertEqual(self.check_nightly(REVISION), "build=true\n")

    def test_skip_latest_published_commit_across_pages(self):
        latest = self.entries.pop()
        draft = dict(self.nightly(14), draft=True)
        self.entries = [draft] * 100 + [latest, *self.entries]
        self.assertEqual(self.check_nightly(latest["target_commitish"]), "build=false\n")
        self.assertEqual(self.pages, [1, 2])

    def test_compare_scheduled_commit_with_most_recent_publication(self):
        latest = dict(self.nightly(1), published_at="2024-01-02T00:00:00Z")
        self.entries[0] = latest
        for count in (0, 1, 3):
            with (
                self.subTest(ahead_by=count),
                patch.object(
                    publisher, "api", side_effect=[self.entries, {"ahead_by": count}]
                ) as api,
            ):
                self.assertEqual(publisher.nightly_needed(REVISION), count > 0)
                api.assert_called_with(
                    "GET", f"compare/{latest['target_commitish']}...{REVISION}?per_page=1"
                )

    def test_keep_ten_by_publication_time_across_pages(self):
        latest = self.entries.pop()
        stable = dict(self.nightly(0), tag_name="v1.0.0", prerelease=False)
        self.entries = [stable] * 100 + list(reversed(self.entries))
        publisher.prune_nightlies(latest)
        self.assertEqual(self.pages, [1, 2])
        self.assertEqual(
            self.deleted,
            [
                path
                for i in (3, 2, 1)
                for path in (f"releases/{i}", "git/refs/tags/" + self.nightly(i)["tag_name"])
            ],
        )

    def test_exclude_stable_drafts_manual_prereleases_and_other_tags(self):
        self.entries = self.entries[:10]
        current = self.entries[-1]
        for change in (
            dict(prerelease=False),
            dict(draft=True),
            dict(author={"login": "user"}),
            dict(tag_name="preview"),
            dict(body="manual"),
            dict(target_commitish="b" * 40),
        ):
            self.entries.append(dict(self.nightly(0), **change))
        publisher.prune_nightlies(current)
        self.assertFalse(self.deleted)

    def test_never_remove_a_retargeted_tag_or_promoted_release(self):
        self.entries = self.entries[:12]
        self.moved.add(self.entries[0]["tag_name"])
        self.promoted.add(self.entries[1]["id"])
        publisher.prune_nightlies(self.entries[-1])
        self.assertFalse(self.deleted)


class PublicationTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        environment = patch.dict(os.environ)
        environment.start()
        self.addCleanup(environment.stop)
        self.packages(STABLE)
        self.tag = {"type": "commit", "sha": REVISION}
        self.status = "ahead"
        self.existing = []
        self.upload_error = None
        self.tamper = False
        self.writes = []
        mock = patch.object(publisher, "api", side_effect=self.api)
        self.addCleanup(mock.stop)
        mock.start()

    def packages(self, identity, linux=None):
        for platform, name in NAMES.items():
            windows = platform == "windows"
            payload = io.BytesIO()
            files = {}
            with zipfile.ZipFile(payload, "w") as archive:
                for path in (
                    "source/CMakeLists.txt",
                    "source/tools/prepare_game.py",
                    "source/tools/setup_launcher.py",
                    "source/tools/launcher_dependencies.json",
                    "THIRD-PARTY.txt",
                    "runtime/nstool.exe" if windows else "runtime/nstool",
                ):
                    archive.writestr(path, b"sample")
                    files[path] = {"size": 6, "sha256": hashlib.sha256(b"sample").hexdigest()}
                metadata = identity if windows else (linux or identity)
                manifest = dict(
                    metadata, schema=2, platform=platform, files=files, downloads={"tool": {}}
                )
                archive.writestr("bundle.json", json.dumps(manifest))
            (self.root / name).write_bytes(
                pack(b"MZ" if windows else b"\x7fELF", payload.getvalue())
            )
            wrapper = self.root / PACKAGES[platform]
            wrapper.write_bytes((name + identity["release"]).encode())
            os.environ[f"NABBIT_{platform.upper()}_HASHES"] = " ".join(
                hashlib.sha256(p.read_bytes()).hexdigest() for p in (self.root / name, wrapper)
            )

    def test_missing_or_changed_wrappers_cannot_create_a_draft(self):
        for platform, name in PACKAGES.items():
            self.packages(STABLE)
            wrapper = self.root / name
            wrapper.unlink()
            with self.assertRaises(FileNotFoundError):
                publisher.publish(self.root, STABLE)
            wrapper.write_bytes(b"wrong build")
            with self.assertRaisesRegex(PreparationError, f"tested {platform} pair"):
                publisher.publish(self.root, STABLE)
            self.assertFalse(self.writes)

    def test_missing_test_attestation_prevents_publication(self):
        del os.environ["NABBIT_WINDOWS_HASHES"]
        with self.assertRaisesRegex(PreparationError, "tested windows pair"):
            publisher.publish(self.root, STABLE)
        self.assertFalse(self.writes)

    def test_corrupt_launcher_cannot_create_a_draft(self):
        launcher = self.root / NAMES["linux"]
        launcher.write_bytes(launcher.read_bytes()[:-1])
        with self.assertRaisesRegex(PreparationError, "digest"):
            publisher.publish(self.root, STABLE)
        self.assertFalse(self.writes)

    def api(self, method, path, body=None):
        if method != "GET":
            self.writes.append((method, path))
        if path == f"compare/{REVISION}...main?per_page=1":
            return {"status": self.status}
        if path.startswith("git/matching-refs/tags/"):
            name = path.removeprefix("git/matching-refs/")
            return [{"ref": f"refs/{name}", "object": self.tag}] if self.tag else []
        if path == "git/tags/annotated":
            return {"object": {"type": "commit", "sha": REVISION}}
        if path.startswith("releases?"):
            return self.existing.copy()
        if path == "releases" and method == "POST":
            self.assertTrue(body["draft"])
            self.existing.append(
                dict(body, id=42, assets=[], author={"login": "github-actions[bot]"})
            )
            return self.existing[-1]
        if path.startswith("releases/42/assets?name="):
            self.assertTrue(self.existing[-1]["draft"])
            self.assertEqual(path.split("=")[1], body.name)
            if self.upload_error == body.name:
                raise OSError("upload failed")
            digest = hashlib.sha256(body.read_bytes()).hexdigest()
            assets = self.existing[-1]["assets"]
            assets.append(
                dict(
                    id=len(assets),
                    name=body.name,
                    state="uploaded",
                    size=body.stat().st_size,
                    digest="sha256:" + ("bad" if self.tamper else digest),
                )
            )
            return assets[-1]
        if path.startswith("releases/assets/") and method == "DELETE":
            self.assertTrue(self.existing[-1]["draft"])
            assets = self.existing[-1]["assets"]
            assets.remove(next(a for a in assets if a["id"] == int(path.split("/")[-1])))
            return None
        if path == "releases/42":
            record = self.existing[-1]
            if method == "PATCH":
                self.assertEqual(
                    {a["name"] for a in record["assets"]},
                    {*NAMES.values(), *PACKAGES.values(), "SHA256SUMS"},
                )
                self.assertFalse(body["draft"])
                record.update(body)
                if self.tag is None and record["prerelease"]:
                    self.tag = {"type": "commit", "sha": record["target_commitish"]}
            return record
        self.fail((method, path))

    def test_stable_uses_an_existing_annotated_tag_and_verifies_every_download(self):
        self.tag = {"type": "tag", "sha": "annotated"}
        result = publisher.publish(self.root, STABLE)
        self.assertEqual(result["make_latest"], "true")
        self.assertTrue(result["generate_release_notes"])
        self.assertFalse(result["prerelease"])
        self.assertEqual(result["target_commitish"], REVISION)
        sums = (self.root / "SHA256SUMS").read_text().splitlines()
        self.assertEqual(
            sums,
            [
                f"{hashlib.sha256((self.root / n).read_bytes()).hexdigest()}  {n}"
                for n in (*NAMES.values(), *PACKAGES.values())
            ],
        )
        self.writes.clear()
        publisher.publish(self.root, STABLE)
        self.assertFalse(self.writes)

    def test_wrong_tag_or_unmerged_commit_is_rejected(self):
        self.status = "diverged"
        with self.assertRaisesRegex(PreparationError, "main"):
            publisher.publish(self.root, STABLE)
        self.status = "identical"
        self.tag["sha"] = "f" * 40
        with self.assertRaisesRegex(PreparationError, "tested commit"):
            publisher.publish(self.root, STABLE)
        self.tag = None
        with self.assertRaisesRegex(PreparationError, "Missing release tag"):
            publisher.publish(self.root, STABLE)
        self.assertFalse(self.writes)

    def test_missing_or_mixed_builds_cannot_create_a_draft(self):
        (self.root / NAMES["windows"]).unlink()
        with self.assertRaises(FileNotFoundError):
            publisher.publish(self.root, STABLE)
        for change in (
            {"revision": "f" * 40},
            {"channel": "nightly"},
            {"release": "v1.2.4"},
            {"version": STABLE["version"] + "-development"},
        ):
            self.packages(STABLE, dict(STABLE, **change))
            with self.assertRaisesRegex(PreparationError, "metadata"):
                publisher.publish(self.root, STABLE)
        self.assertFalse(self.writes)

    def test_retry_repairs_an_interrupted_draft(self):
        self.upload_error = NAMES["linux"]
        with self.assertRaises(OSError):
            publisher.publish(self.root, STABLE)
        self.assertTrue(self.existing[0]["draft"])
        self.assertEqual(len(self.existing[0]["assets"]), 1)
        self.upload_error = None
        self.assertFalse(publisher.publish(self.root, STABLE)["draft"])
        self.assertEqual(len(self.existing), 1)

    def test_wrong_remote_digest_never_publishes(self):
        self.tamper = True
        with self.assertRaisesRegex(PreparationError, "assets"):
            publisher.publish(self.root, STABLE)
        self.assertTrue(self.existing[0]["draft"])

    def test_conflicting_release_is_untouched(self):
        self.existing.append(
            dict(tag_name="v1.2.3", author={"login": "maintainer"}, draft=True, body="")
        )
        with self.assertRaisesRegex(PreparationError, "unrelated"):
            publisher.publish(self.root, STABLE)
        self.assertFalse(self.writes)

    @patch("nabbit_tools.bundle_build.version", return_value=REVISION + " 1704067200")
    def test_only_stable_tag_pushes_and_scheduled_main_runs_are_allowed(self, unused):
        with patch.dict(
            os.environ, GITHUB_EVENT_NAME="push", GITHUB_REF="refs/tags/v1.2.3", GITHUB_SHA=REVISION
        ):
            self.assertEqual(publisher.release_identity(), STABLE)
            with patch.dict(os.environ, GITHUB_EVENT_NAME="schedule", GITHUB_REF="refs/heads/main"):
                self.assertEqual(publisher.release_identity(), NIGHTLY)
            for overrides in (
                {"GITHUB_REF": "refs/heads/main"},
                {"GITHUB_EVENT_NAME": "schedule"},
                {"GITHUB_EVENT_NAME": "schedule", "GITHUB_REF": "refs/heads/feature"},
                {"GITHUB_EVENT_NAME": "pull_request"},
                {"GITHUB_EVENT_NAME": "workflow_dispatch"},
                {"GITHUB_EVENT_NAME": "workflow_dispatch", "GITHUB_REF": "refs/heads/main"},
                {"GITHUB_REF": "refs/tags/" + NIGHTLY["release"]},
                {"GITHUB_REF": "refs/heads/feature"},
                {"GITHUB_REF": "refs/tags/v1.0.0-rc1"},
                {"GITHUB_SHA": "a" * 40},
            ):
                with patch.dict(os.environ, overrides), self.assertRaises(PreparationError):
                    publisher.release_identity()

    def test_main_can_advance_during_a_nightly_build(self):
        self.packages(NIGHTLY)
        self.tag = None
        result = publisher.publish(self.root, NIGHTLY)
        self.assertTrue(result["prerelease"])
        self.assertEqual(result["make_latest"], "false")
        self.assertEqual(result["tag_name"], NIGHTLY["release"])
        self.assertEqual(self.tag["sha"], REVISION)
        self.writes.clear()
        publisher.publish(self.root, NIGHTLY)
        self.assertFalse(self.writes)

    def test_existing_nightly_tag_must_point_at_this_build(self):
        self.packages(NIGHTLY)
        self.tag["sha"] = "a" * 40
        with self.assertRaisesRegex(PreparationError, "tested commit"):
            publisher.publish(self.root, NIGHTLY)
        self.assertFalse(self.writes)


if __name__ == "__main__":
    unittest.main()
