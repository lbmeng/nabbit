"""Publish a matched pair of tested Nabbit launcher downloads on GitHub."""

import argparse
from contextlib import closing
from http.client import HTTPSConnection, HTTPException
import json
import os
from pathlib import Path
import re
import subprocess
import tarfile
import zipfile

from archive_launcher import LINUX_ARCHIVE, LINUX_ROOT, WINDOWS_ARCHIVE, WINDOWS_ROOT
from nabbit_tools.bundle_build import STABLE_TAG, bundle_identity
from nabbit_tools.preparation import file_digest
from nabbit_tools.process import PreparationError


NIGHTLIES_TO_KEEP = 10


def api(method, path, body=None):
    """Send JSON or stream an asset to GitHub without loading it into memory."""
    upload = isinstance(body, Path)
    host = "uploads.github.com" if upload else "api.github.com"
    endpoint = f"/repos/{os.environ['GITHUB_REPOSITORY']}/{path}"
    headers = {
        "Authorization": "Bearer " + os.environ["GH_TOKEN"],
        "User-Agent": "Nabbit-release",
        "Accept": "application/vnd.github+json",
    }
    with closing(HTTPSConnection(host, timeout=300)) as connection:
        if upload:
            headers["Content-Type"] = "application/octet-stream"
            headers["Content-Length"] = str(body.stat().st_size)
            with body.open("rb") as stream:
                connection.request(method, endpoint, stream, headers)
        else:
            headers["Content-Type"] = "application/json"
            connection.request(
                method, endpoint, json.dumps(body) if body is not None else None, headers
            )
        response = connection.getresponse()
        data = response.read()
        if not 200 <= response.status < 300:
            raise PreparationError(
                f"GitHub {method} {path}: HTTP {response.status}: {data[:512]!r}"
            )
        return json.loads(data) if data else None


def releases():
    page = 1
    while True:
        items = api("GET", f"releases?per_page=100&page={page}")
        yield from items
        if len(items) < 100:
            break
        page += 1


def tag_commit(tag):
    refs = api("GET", f"git/matching-refs/tags/{tag}")
    obj = next((r["object"] for r in refs if r["ref"] == f"refs/tags/{tag}"), None)
    if obj is None:
        return None
    while obj["type"] == "tag":
        obj = api("GET", "git/tags/" + obj["sha"])["object"]
    return obj["sha"] if obj["type"] == "commit" else ""


def check_tag(identity, *, allow_missing=False):
    tag = identity["release"]
    commit = tag_commit(tag)
    if commit is None:
        if allow_missing:
            return
        raise PreparationError(f"Missing release tag {tag}")
    if commit != identity["revision"]:
        raise PreparationError(f"Tag {tag} does not point to the tested commit")


def marker(revision):
    return f"<!-- nabbit-launcher:{revision} -->"


def managed_nightly(release):
    revision = release["target_commitish"]
    return (
        release["prerelease"]
        and not release["draft"]
        and release["published_at"]
        and (release["author"] or {}).get("login") == "github-actions[bot]"
        and re.fullmatch("[0-9a-f]{40}", revision or "")
        and re.fullmatch(r"nightly-[0-9]{8}-" + revision[:12], release["tag_name"])
        and marker(revision) in (release["body"] or "")
    )


def prune_nightlies(current):
    # Finish pagination before deleting anything, even on a retry
    published = {r["id"]: r for r in releases() if managed_nightly(r)}
    if not managed_nightly(current):
        raise PreparationError("Cannot identify the published nightly")
    published[current["id"]] = current
    ordered = sorted(published.values(), key=lambda r: (r["published_at"], r["id"]), reverse=True)
    for old in ordered[NIGHTLIES_TO_KEEP:]:
        tag = old["tag_name"]
        endpoint = f"releases/{old['id']}"
        live = api("GET", endpoint)
        if (
            not managed_nightly(live)
            or live["tag_name"] != tag
            or live["target_commitish"] != old["target_commitish"]
            or tag_commit(tag) != old["target_commitish"]
        ):
            print(f"Leaving changed release or tag {tag} untouched")
            continue
        api("DELETE", endpoint)
        api("DELETE", f"git/refs/tags/{tag}")
        print(f"Removed {tag}")


def check_manifest(stream, identity, launcher):
    manifest = json.loads(stream.read(32 * 1024 * 1024 + 1))
    if (
        manifest.get("schema") != 1
        or manifest.get("paths", {}).get("launcher") != launcher
        or any(manifest.get(key) != value for key, value in identity.items())
    ):
        raise PreparationError(f"Wrong platform or release metadata for {launcher}")


def prepare_assets(directory, identity):
    """Read only the two manifests in the privileged job. Never run downloaded code."""
    windows, linux = directory / WINDOWS_ARCHIVE, directory / LINUX_ARCHIVE
    with zipfile.ZipFile(windows) as archive, archive.open(f"{WINDOWS_ROOT}/bundle.json") as stream:
        check_manifest(stream, identity, "NabbitLauncher.exe")
    with tarfile.open(linux, "r|gz") as archive:
        first = archive.next()
        if not first or not first.isfile() or first.name != f"{LINUX_ROOT}/bundle.json":
            raise PreparationError("Missing Linux launcher manifest")
        with archive.extractfile(first) as stream:
            check_manifest(stream, identity, "NabbitLauncher")
    hashes = {path.name: file_digest(path) for path in (windows, linux)}
    sums = directory / "SHA256SUMS"
    sums.write_bytes("".join(f"{sha}  {name}\n" for name, sha in hashes.items()).encode("ascii"))
    hashes[sums.name] = file_digest(sums)
    return {
        name: (directory.joinpath(name).stat().st_size, "sha256:" + sha)
        for name, sha in hashes.items()
    }


def verify_assets(release, expected):
    assets = release["assets"]
    if (
        len(assets) != len(expected)
        or any(a["state"] != "uploaded" for a in assets)
        or {a["name"]: (a["size"], a.get("digest")) for a in assets} != expected
    ):
        raise PreparationError("GitHub assets do not match the tested downloads")


def publish(directory, identity):
    tag, revision = identity["release"], identity["revision"]
    nightly = identity["channel"] == "nightly"
    comparison = api("GET", f"compare/{revision}...main?per_page=1")
    if comparison["status"] not in ("identical", "ahead"):
        raise PreparationError("Only commits on main can be released")
    check_tag(identity, allow_missing=nightly)
    expected = prepare_assets(directory, identity)
    release = next((r for r in releases() if r["tag_name"] == tag), None)
    if release:
        if (
            release["author"]["login"] != "github-actions[bot]"
            or marker(revision) not in (release["body"] or "")
            or release["prerelease"] != nightly
        ):
            raise PreparationError(f"Refusing to replace an unrelated release for {tag}")
        if not release["draft"]:
            check_tag(identity)
            verify_assets(release, expected)
            return release
    else:
        notes = (
            "Download the Windows x64 ZIP or Linux x86-64 tarball and extract the entire directory. "
            "Verify the download against `SHA256SUMS`. No game files or keys are included.\n\n"
            f"Built from {revision}.\n\n{marker(revision)}"
        )
        release = api(
            "POST",
            "releases",
            {
                "tag_name": tag,
                "target_commitish": revision,
                "name": f"Nabbit {tag}",
                "body": notes,
                "draft": True,
                "prerelease": nightly,
                "generate_release_notes": not nightly,
            },
        )

    # A failed upload can leave an incomplete asset in our draft
    endpoint = f"releases/{release['id']}"
    if (
        not release["draft"]
        or any(a["name"] not in expected for a in release["assets"])
        or (nightly and release["target_commitish"] != revision)
    ):
        raise PreparationError(f"Unexpected release state for {tag}")
    for asset in release["assets"]:
        api("DELETE", f"releases/assets/{asset['id']}")
    for name in expected:
        api("POST", f"{endpoint}/assets?name={name}", directory / name)
    draft = api("GET", endpoint)
    if (
        not draft["draft"]
        or draft["tag_name"] != tag
        or draft["prerelease"] != nightly
        or (nightly and draft["target_commitish"] != revision)
    ):
        raise PreparationError(f"Draft changed during upload for {tag}")
    verify_assets(draft, expected)
    check_tag(identity, allow_missing=nightly)
    result = api("PATCH", endpoint, {"draft": False, "make_latest": "false" if nightly else "true"})
    if result["draft"] or result["tag_name"] != tag or result["prerelease"] != nightly:
        raise PreparationError(f"Failed to publish {tag}")
    check_tag(identity)
    verify_assets(result, expected)
    return result


def release_identity():
    ref = os.environ["GITHUB_REF"]
    if os.environ["GITHUB_EVENT_NAME"] != "push":
        raise PreparationError("Only push events can publish")
    if ref == "refs/heads/main":
        label = "nightly"
    elif ref.startswith("refs/tags/") and STABLE_TAG.fullmatch(ref.removeprefix("refs/tags/")):
        label = ref.removeprefix("refs/tags/")
    else:
        raise PreparationError("Expected main or a stable tag")
    identity = bundle_identity(Path(__file__).resolve().parents[1], label)
    if identity["revision"] != os.environ["GITHUB_SHA"]:
        raise PreparationError("Checkout does not match the triggering commit")
    return identity


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    args = parser.parse_args()
    try:
        result = publish(args.directory, release_identity())
        print(f"Published {result['html_url']}")
        if result["prerelease"]:
            prune_nightlies(result)
    except (
        OSError,
        HTTPException,
        KeyError,
        ValueError,
        tarfile.TarError,
        zipfile.BadZipFile,
        subprocess.CalledProcessError,
        PreparationError,
    ) as error:
        parser.exit(1, f"Launcher release: {error}\n")


if __name__ == "__main__":
    main()
