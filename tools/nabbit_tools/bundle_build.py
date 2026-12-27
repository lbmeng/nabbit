"""Stage the source tree and verify relocatable launcher packages."""

from datetime import datetime, timezone
import json
from pathlib import Path
import re
import shutil
import subprocess
import uuid

from .bundle import Bundle, PATHS
from .identity import (
    DESKTOP_TEMPLATE,
    PROFILE,
    application_id,
    desktop_entry,
    profile_bytes,
    release_profile,
)
from .preparation import file_digest
from .process import PreparationError


NSTOOL_REVISION = "e89ea84bd70c11b67ebec9153fb4a446f18a9d3d"
SOURCE_DIRS = {"src", "cmake", "tools", "third_party", "tests"}
COMPONENT = r"(?:0|[1-9][0-9]*)"
STABLE_TAG = re.compile(rf"v{COMPONENT}\.{COMPONENT}\.{COMPONENT}")


def copy_tree(source, destination):
    shutil.copytree(
        source, destination, ignore=shutil.ignore_patterns("__pycache__", "*.pyc", "*.pyo", ".git")
    )


def source_files(source):
    result = subprocess.run(["git", "ls-files", "-z"], cwd=source, check=True, capture_output=True)
    files = []
    for name in result.stdout.decode("utf-8").split("\0"):
        if not name:
            continue
        path = Path(name)
        if path.parts[0] in SOURCE_DIRS or name in {
            "CMakeLists.txt",
            "LICENSE",
            "README.md",
            PROFILE,
        }:
            if path.suffix.lower() in {
                ".keys",
                ".nsp",
                ".xci",
                ".nca",
                ".bin",
                ".exe",
                ".dll",
                ".so",
            }:
                raise PreparationError(f"Private or generated input cannot be packaged: {name}")
            if not (source / path).is_file() or (source / path).resolve() != source / path:
                raise PreparationError(f"Source package inputs must be regular files: {name}")
            files.append(path)
    return files


def source_entries(source):
    """Yield source paths and replacement bytes for generated files."""
    profile = release_profile(source)
    for path in source_files(source):
        yield path, profile_bytes(profile) if path.as_posix() == PROFILE else None
        if path == DESKTOP_TEMPLATE:
            app_id = application_id(profile)
            yield path.with_name(app_id + ".desktop"), desktop_entry(source, app_id)


def version(command):
    result = subprocess.run(
        list(map(str, command)),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        check=True,
        timeout=30,
    )
    return result.stdout.strip()


def bundle_identity(source, release, dirty=False):
    """Use the commit time so both hosts and retries name the same nightly."""
    revision, timestamp = version(
        ["git", "-C", source, "show", "-s", "--format=%H %ct", "HEAD"]
    ).split()
    short = revision[:12]
    identity = {"revision": revision, "version": short + ("-development" if dirty else "")}
    if not release:
        return identity
    if dirty:
        raise PreparationError("A release cannot use --allow-dirty")
    if release == "nightly":
        date = datetime.fromtimestamp(int(timestamp), timezone.utc)
        identity.update(channel="nightly", release=f"nightly-{date:%Y%m%d}-{short}")
    elif len(release) <= 64 and STABLE_TAG.fullmatch(release):
        identity.update(channel="stable", release=release)
    else:
        raise PreparationError("Expected nightly or a vMAJOR.MINOR.PATCH release tag")
    return identity


def package_source(args):
    source = Path(__file__).resolve().parents[2]
    if args.output.exists():
        raise PreparationError("Choose a new package output directory")
    if not args.allow_dirty:
        result = subprocess.run(
            ["git", "status", "--porcelain"], cwd=source, capture_output=True, check=True
        )
        if result.stdout:
            raise PreparationError("Commit or clean source changes before packaging a release")
    return source


def stage_source(args, source):
    temporary = args.output.with_name(args.output.name + "." + uuid.uuid4().hex + ".tmp")
    temporary.mkdir(parents=True)
    for path, data in source_entries(source):
        target = temporary / "source" / path
        target.parent.mkdir(parents=True, exist_ok=True)
        if data is None:
            shutil.copy2(source / path, target)
        else:
            target.write_bytes(data)
    runtime = temporary / "runtime"
    runtime.mkdir()
    return temporary


def finish_bundle(args, source, temporary, versions, sdk_identity):
    licenses = temporary / "licenses"
    licenses.mkdir(exist_ok=True)
    for name, filename in (
        ("nstool_src", "LICENSE"),
        ("toolchain", "LICENSE"),
        ("mbedtls", "LICENSE"),
        ("fmt", "LICENSE.rst"),
        ("lz4", "LICENSE"),
    ):
        shutil.copy2(args.nstool_sources / (name + "-src") / filename, licenses / (name + ".txt"))
    shutil.copy2(source / "third_party/libpietendo/LICENSE", licenses / "libpietendo.txt")
    shutil.copy2(source / "docs/launcher.md", temporary / "README.md")
    for name in ("settings.md", "saves.md"):
        shutil.copy2(source / "docs" / name, temporary / name)
    files = {}
    for path in sorted(temporary.rglob("*")):
        if path.is_file():
            files[path.relative_to(temporary).as_posix()] = {
                "size": path.stat().st_size,
                "sha256": file_digest(path),
            }
    manifest = {
        "schema": 1,
        **bundle_identity(source, args.release, args.allow_dirty),
        "paths": PATHS,
        "tools": versions,
        "graphics_sdk": sdk_identity,
        "files": files,
    }
    data = (json.dumps(manifest, ensure_ascii=False, sort_keys=True, indent=2) + "\n").encode(
        "utf-8"
    )
    if len(data) > 32 * 1024 * 1024:
        raise PreparationError("Package manifest exceeds its size limit")
    (temporary / "bundle.json").write_bytes(data)
    Bundle(temporary).verify()
    temporary.rename(args.output)
    print(
        json.dumps(
            {
                "package": str(args.output),
                "version": manifest["version"],
                "files": len(files),
                "bytes": sum(item["size"] for item in files.values()),
            },
            ensure_ascii=False,
        )
    )
