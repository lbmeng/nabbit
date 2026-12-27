"""Exercise a real release from an empty cache, then without any host build tools."""

import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

from test_launcher_bootstrap import check_direct_play
from test_launcher_headless import setup_command
from recomp_profile import arguments, check_desktop_entry, profile
from build_single_launcher import NAMES, inspect_launcher
from nabbit_tools.host import EXE_SUFFIX, WINDOWS
from nabbit_tools.icon import icon_png
from nabbit_tools.identity import application_id
from nabbit_tools.nstool import Nstool
from nabbit_tools.preparation import file_digest


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("launcher", type=Path)
    parser.add_argument(
        "--import-cache", type=Path, help="run entirely offline with pinned downloads"
    )
    args = parser.parse_args()
    platform = "windows" if WINDOWS else "linux"
    manifest = inspect_launcher(args.launcher, platform)
    assert args.launcher.name == NAMES[platform]
    assert not any(
        Path(n).suffix.lower() in {".keys", ".xci", ".nsp", ".nca", ".bin", ".dll", ".so"}
        or n.startswith("source/docs/")
        for n in manifest["files"]
    )
    with tempfile.TemporaryDirectory(prefix="nb-") as temporary:
        home = Path(temporary).resolve()
        folder = home / "离线 Nabbit"
        folder.mkdir()
        launcher = folder / args.launcher.name
        shutil.copy2(args.launcher, launcher)
        managed = home / "工具 目录"
        cache = managed / "cache"
        env = dict(
            os.environ,
            NABBIT_CACHE_DIR=str(cache),
            NABBIT_USER_DIR=str(home / "user"),
            PYTHONDONTWRITEBYTECODE="1",
            PYTHONNOUSERSITE="1",
            SDL_RENDER_DRIVER="software",
        )
        if WINDOWS:
            system = Path(os.environ["SystemRoot"])
            env["PATH"] = os.pathsep.join(map(str, (system / "System32", system)))
        else:
            env["PATH"] = str(home / "no-tools")
        if args.import_cache:
            env["NABBIT_OFFLINE"] = "1"

        def run(*command, success=True, timeout=240, environment=None, program=None):
            proc = subprocess.run(
                [*(program or [launcher]), *command],
                cwd=home,
                env=environment or env,
                timeout=timeout,
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
            )
            text = proc.stdout.decode("utf-8", "replace")
            if (proc.returncode == 0) != success:
                raise AssertionError((command, proc.returncode, text[-5000:]))
            return text

        run("--check-window")
        run("--verify-package")
        app_id = application_id(profile())
        assert run("--print-app-id").strip() == app_id
        identity = json.loads(run("--version"))
        assert all(identity[k] == manifest[k] for k in ("revision", "version", "platform"))
        if "release" in manifest:
            assert (
                identity["release"] == manifest["release"]
                and identity["channel"] == manifest["channel"]
            )
        licenses = run("--licenses")
        invalid = dict(env, RECOMPLAUNCHER_DATA="relative")
        assert "--prepare-game" in run("--help", environment=invalid)
        assert json.loads(run("--version", environment=invalid)) == identity
        assert run("--licenses", environment=invalid) == licenses
        run("--verify-package", environment=invalid)
        run("--cache-dir", environment=invalid, success=False)
        for name in ("SDL3", "Dear ImGui", "Noto", "miniz", "NSTool", "Mbed TLS", "Apache License"):
            assert name in licenses, name
        cache_root = cache / "launcher-v1"
        assert Path(run("--cache-dir").strip()) == cache_root
        assert not cache.exists()
        assert list(folder.iterdir()) == [launcher]
        print("Standalone launcher, metadata and licenses verified", flush=True)
        setup = (
            ("--import-cache", args.import_cache.resolve())
            if args.import_cache
            else ("--prepare-cache",)
        )
        log = run(*setup, timeout=3600)
        assert "download-tools" in log and "install-tools" in log
        ready = json.loads(log.splitlines()[-1])
        source, runtime = Path(ready["source"]), Path(ready["runtime"])
        paths = [source, runtime, Path(ready["nstool"])]
        assert all(p.resolve().is_relative_to(cache) for p in paths)
        assert paths[2] == source.parent / "runtime" / ("nstool" + EXE_SUFFIX)
        for area in ("sources", "tools"):
            scratch = list((cache_root / area).glob(".tmp-*"))
            assert not scratch, f"Installation left temporary directories: {scratch}"
        backend = subprocess.run(
            [ready["nstool"], "--help"],
            cwd=home,
            env=env,
            timeout=30,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
        )
        assert (
            backend.returncode in (0, 1) and f"NSTool v{Nstool.VERSION}".encode() in backend.stdout
        )
        for name, record in manifest["files"].items():
            path = source.parent / name
            assert path.stat().st_size == record["size"] and file_digest(path) == record["sha256"]
        for record in manifest["downloads"].values():
            path = cache_root / "downloads" / record["sha256"]
            assert file_digest(path) == record["sha256"]
        assert not any(
            p.name.lower().startswith(("_tkinter", "tcl8", "tcl9", "tk8", "tk9", "pythonw.exe"))
            for p in (runtime / "python").rglob("*")
        )
        if not WINDOWS:
            icon = subprocess.check_output([launcher, "--print-icon"], env=env, timeout=30)
            assert icon == icon_png(source / "src/common/assets/nabbit.ico")
        print("Cold tool installation and embedded source verified", flush=True)

        env["NABBIT_OFFLINE"] = "1"
        signature = (runtime.parent / "index.json").stat().st_mtime_ns
        (source / "README.md").write_bytes(b"damaged")
        run("--verify-cache", success=False)
        log = run("--prepare-cache")
        assert "reused" in log and "download-tools" not in log
        assert file_digest(source / "README.md") == manifest["files"]["source/README.md"]["sha256"]
        assert (runtime.parent / "index.json").stat().st_mtime_ns == signature
        print("Offline reuse and damaged source repair passed", flush=True)

        python = runtime / ("python/python.exe" if WINDOWS else "python/bin/python3")
        shutil.copy2(launcher, home / "launcher.bin")
        subprocess.run(
            [
                python,
                "-I",
                "-B",
                "-X",
                "utf8",
                source / "tests/test_launcher_bundle.py",
                "--runtime",
                runtime,
            ],
            cwd=home,
            env=env,
            check=True,
        )
        run("--verify-cache")
        fixture = home / "离线 build" / ("nabbit-launcher-fixture" + EXE_SUFFIX)

        # Drive the real worker through the managed entry point with an incomplete import
        stored = json.loads((source / "recomplauncher.json").read_text(encoding="utf-8"))
        assert stored == profile()
        check_desktop_entry(source / "src/launcher" / (app_id + ".desktop"), app_id)
        incomplete = home / "import"
        incomplete.mkdir()
        (incomplete / "import.json").write_bytes(b"{}")
        invocation = dict(env, RECOMPLAUNCHER="1", RECOMPLAUNCHER_DATA=str(managed))
        invocation.pop("NABBIT_CACHE_DIR")
        command = arguments(stored, "prepare", game=incomplete)
        abandoned = cache_root / "tools/.tmp-0123456789abcdef"
        abandoned.mkdir()
        blocked = run(
            *command,
            success=False,
            environment=invocation,
            program=[fixture, "--free-gib", "0", launcher],
        )
        assert "16 GiB" in blocked and not abandoned.exists()
        assert not (managed / "installation/prepare.json").exists()
        result = run(
            *command,
            success=False,
            environment=invocation,
            program=setup_command(launcher, fixture, managed, 16),
        )
        assert "progress 0." in result and "progress 1 " not in result
        install = managed / "installation"
        state = json.loads((install / "prepare.json").read_text(encoding="utf-8"))
        assert state["status"] == "failed", result
        assert not (install / "current-build.json").exists() and not list(
            install.glob("request-*.json")
        )
        assert (runtime.parent / "index.json").stat().st_mtime_ns == signature
        print("Managed preparation rejected an incomplete import without publishing", flush=True)

        libraries = None
        if not WINDOWS:
            libraries = home / "installed-libraries"
            libraries.mkdir()
            for name in ("libSDL3.so.0", "libshaderc.so.1"):
                shutil.copy2(runtime / "graphics-sdk/lib" / name, libraries)
        run("--clear-cache")
        areas = [cache_root / name for name in ("sources", "tools", "downloads")]
        remaining = [p for p in paths + areas if p.exists()]
        assert not remaining, f"Cache cleanup left paths behind: {remaining}"
        check_direct_play(launcher, fixture, home, env, libraries)
        run("--verify-package")
        run("--import-cache", folder, success=False)
        run("--prepare-cache", success=False)
        run("--verify-cache", success=False)
        assert not runtime.exists()
        assert list(folder.iterdir()) == [launcher]
        print("Relocated launcher and direct play passed without cached tools", flush=True)


if __name__ == "__main__":
    main()
