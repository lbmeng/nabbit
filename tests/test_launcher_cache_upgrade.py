"""Upgrade an isolated offline tool cache without network access or real SDKs."""

import io
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from build_single_launcher import digest, pack
from link_fixtures import linked_entry
from nabbit_tools.bundle import PATHS, PROGRAMS
from nabbit_tools.host import WINDOWS
from nabbit_tools.preparation import atomic_json, exclusive_lock


def record(data):
    return {"size": len(data), "sha256": digest(data)}


def launcher(binary, destination, key, legacy=()):
    files = {}
    payload = io.BytesIO()
    with zipfile.ZipFile(payload, "w") as archive:
        for name in (
            "source/tools/prepare_game.py",
            "source/tools/setup_launcher.py",
            "source/CMakeLists.txt",
            "source/tools/launcher_dependencies.json",
            "THIRD-PARTY.txt",
            PATHS["nstool"],
        ):
            files[name] = record(b"fixture")
            archive.writestr(name, b"fixture")
        manifest = dict(
            schema=2,
            platform="windows" if WINDOWS else "linux",
            revision="a" * 40,
            downloads={"test": {**record(b"missing"), "url": "https://example.org/input"}},
            runtime=key,
            files=files,
        )
        if legacy:
            manifest["legacy_runtimes"] = legacy
        archive.writestr("bundle.json", json.dumps(manifest))
    destination.write_bytes(pack(binary.read_bytes(), payload.getvalue()))
    destination.chmod(0o755)
    return destination


def install(root, key):
    directory = root / "tools" / key[:20]
    files = {}
    for name in PROGRAMS | {"runtime/graphics-sdk/graphics-sdk.json"}:
        if not name.startswith("runtime/") or name == PATHS["nstool"]:
            continue
        path = directory / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(b"tool")
        path.chmod(0o755)
        files[path.relative_to(directory / "runtime").as_posix()] = record(b"tool")
    atomic_json(directory / "index.json", {"files": files, "key": key})
    return directory


def main():
    binary = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(prefix="cache-upgrade-") as temp:
        home = Path(temp).resolve()
        cache = home / "工具 cache"
        root = cache / "launcher-v1"
        env = dict(os.environ, NABBIT_OFFLINE="1", NABBIT_CACHE_DIR=str(cache))
        old, new = digest(b"old"), digest(b"new")
        before = launcher(binary, home / ("before" + binary.suffix), old)
        after = launcher(binary, home / ("after" + binary.suffix), new, [old])

        def run(app, command="--prepare-cache", success=True):
            proc = subprocess.run(
                [app, command], cwd=home, env=env, capture_output=True, timeout=30
            )
            assert proc.returncode == (0 if success else 1), (proc.returncode, proc.stderr)
            if success:
                assert b'"reused"' in proc.stdout and b"download-tools" not in proc.stdout
                return Path(json.loads(proc.stdout.splitlines()[-1])["runtime"])

        root.mkdir(parents=True)
        (root / "owner").write_bytes(b"Nabbit Launcher 1\n")
        tools = install(root, old)
        index = tools / "index.json"
        stamp = index.stat().st_mtime_ns
        assert run(before) == tools / "runtime"
        stale = [root / folder / ".tmp-1234567890abcdef" for folder in ("tools", "sources")]
        for directory in stale:
            directory.mkdir()
            (directory / "partial").write_bytes(b"abandoned")
        keep = (root / "tools/.tmp-manual", root / "downloads/transfer.part")
        for path in keep:
            path.parent.mkdir(exist_ok=True)
            path.write_bytes(b"keep")
        with exclusive_lock(root / "cache.lock", "busy"):
            run(after, success=False)
        assert run(before, "--verify-cache") == tools / "runtime"
        assert all(d.exists() for d in stale)
        assert run(after) == tools / "runtime"
        assert not any(d.exists() for d in stale)
        assert all(p.read_bytes() == b"keep" for p in keep)
        assert run(after, "--verify-cache") == run(before)
        assert index.stat().st_mtime_ns == stamp and not (root / "tools" / new[:20]).exists()
        unrelated = launcher(binary, home / ("unrelated" + binary.suffix), new)
        run(unrelated, success=False)
        invalid = launcher(binary, home / ("invalid" + binary.suffix), new, ["../other"])
        run(invalid, "--verify-package", success=False)
        (tools / PATHS["ninja"]).write_bytes(b"bad!")
        run(after, "--verify-cache", success=False)
        run(after, success=False)
        # Clearing the cache must not follow a link into an unrelated directory
        outside = home / "outside"
        (root / "tools").rename(outside)
        with linked_entry(root / "tools", outside):
            run(after, "--clear-cache", success=False)
            assert (outside / old[:20] / "index.json").is_file()
    print("Offline upgrades, cache integrity and interrupted setup recovery passed")


if __name__ == "__main__":
    main()
