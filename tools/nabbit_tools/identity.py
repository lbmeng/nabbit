"""Resolve the project identity for local builds and packaged sources."""

import json
import os
from pathlib import Path
import re
import subprocess
from urllib.parse import urlsplit


PROFILE = "repository.json"
DESKTOP_TEMPLATE = Path("src/launcher/Nabbit.desktop.in")


def github_origin(url):
    if url.startswith("git@github.com:"):
        path = url.removeprefix("git@github.com:")
    else:
        remote = urlsplit(url)
        if remote.scheme not in ("https", "ssh", "git") or remote.hostname != "github.com":
            raise ValueError("Set GITHUB_REPOSITORY=owner/name for a non-GitHub origin")
        path = remote.path.removeprefix("/")
    return path.removesuffix("/").removesuffix(".git")


def checkout_repository(source):
    if "GITHUB_REPOSITORY" in os.environ:
        return os.environ["GITHUB_REPOSITORY"]
    # Do not accidentally use a parent repository for an extracted source tree
    if (source / ".git").exists():
        result = subprocess.run(
            ["git", "config", "--local", "--get", "remote.origin.url"],
            cwd=source,
            text=True,
            encoding="utf-8",
            capture_output=True,
        )
        if result.returncode == 0:
            return github_origin(result.stdout.strip())
    raise ValueError("Set GITHUB_REPOSITORY=owner/name or configure a GitHub origin")


def release_profile(source):
    path = source / PROFILE
    profile = (
        json.loads(path.read_bytes()) if path.is_file() and not (source / ".git").exists() else {}
    )
    if not isinstance(profile, dict):
        raise ValueError("Expected a repository profile object")
    # A packaged profile is already bound to its original build
    if "repo" not in profile:
        profile["repo"] = checkout_repository(source)
    repo = profile["repo"]
    if (
        not isinstance(repo, str)
        or not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9_-]*/[A-Za-z0-9_.-]+", repo)
        or repo.split("/")[1] in (".", "..")
    ):
        raise ValueError("Expected a GitHub repository in owner/name form")
    return profile


def profile_bytes(profile):
    return (json.dumps(profile, ensure_ascii=False, indent=2) + "\n").encode("utf-8")


def application_id(profile):
    owner = profile["repo"].split("/", 1)[0]
    return f"io.github.{owner}.Nabbit"


def desktop_entry(source, app_id):
    text = (source / DESKTOP_TEMPLATE).read_text(encoding="utf-8")
    return text.replace("@NABBIT_APP_ID@", app_id).encode("utf-8")


if __name__ == "__main__":
    try:
        print(application_id(release_profile(Path(__file__).resolve().parents[2])))
    except (OSError, ValueError) as error:
        raise SystemExit(f"Cannot determine the Nabbit application ID: {error}")
