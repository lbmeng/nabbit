"""Run the real standalone desktop binary without a Python runtime or a ROM."""

import ctypes
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from nabbit_tools.host import GAME, WINDOWS
from nabbit_tools.icon import icon_png
from nabbit_tools.identity import application_id, release_profile
from nabbit_tools.preparation import atomic_json, exclusive_lock, read_json
from prepare_game import PRODUCT_FILES, product_inventory


def wait_for_start(marker, deadline):
    # A rename can expose the marker before Windows allows it to be opened
    while True:
        try:
            event = read_json(marker)
            marker.unlink()
            return event
        except (FileNotFoundError, PermissionError):
            if time.monotonic() >= deadline:
                raise
            time.sleep(0.025)


def wait_for_windows_fixture(pid, deadline):
    import _winapi

    # The launcher returns before the game releases its executable
    try:
        process = _winapi.OpenProcess(_winapi.SYNCHRONIZE, False, pid)
    except OSError as error:
        if error.winerror != 87:  # ERROR_INVALID_PARAMETER if the process has already exited
            raise
        return
    try:
        timeout = max(0, int((deadline - time.monotonic()) * 1000))
        result = _winapi.WaitForSingleObject(process, timeout)
        assert result == _winapi.WAIT_OBJECT_0, (pid, result)
    finally:
        _winapi.CloseHandle(process)


def check_direct_play(binary, fixture, home, environment, libraries=None):
    user = home / "档案 directory"
    user.mkdir()
    settings = user / "settings.ini"
    settings.write_bytes(b"schema=1\ngame.language=zh-Hant\nfuture.key=kept\n")
    workspace = home / "已安装 & offline"
    runtime = workspace / "runtime"
    runtime.mkdir(parents=True)
    directory = workspace / "releases" / "test"
    for name in (*PRODUCT_FILES, "licenses/test.txt"):
        path = directory / name
        path.parent.mkdir(parents=True, exist_ok=True)
        if name == GAME:
            shutil.copy2(fixture, path)
        else:
            path.write_bytes(b"synthetic")
    if libraries:
        shutil.copytree(libraries, directory / "lib")
    record = dict(
        schema=1,
        graphics_prepared=True,
        graphics={"runtime": str(runtime)},
        directory=str(directory),
        files=product_inventory(directory),
    )
    atomic_json(workspace / "current-build.json", record)
    env = dict(
        environment,
        NABBIT_USER_DIR=str(user),
        PYTHONHOME=str(home / "missing-python"),
        PYTHONPATH=str(home / "missing-modules"),
    )

    def run(*args, success=True):
        proc = subprocess.run([binary, *args], cwd=home, env=env, timeout=45, capture_output=True)
        assert proc.returncode == (0 if success else 1), (args, proc.returncode, proc.stderr)
        return proc

    check = settings.read_bytes()
    run("--check-window")
    assert settings.read_bytes() == check
    with exclusive_lock(user / "launcher.lock", "test"):
        run("--check-window", success=False)
    run("--play", home / "missing game", success=False)
    assert settings.read_bytes() == check

    marker = runtime / "started.json"
    for args in [("--play", workspace), ("--play",)]:
        run(*args)
        deadline = time.monotonic() + 15
        event = wait_for_start(marker, deadline)
        if WINDOWS:
            wait_for_windows_fixture(event["pid"], deadline)
        assert Path(event["user"]) == user and Path(event["exe"]).samefile(directory / GAME)
        assert f"launcher.install={workspace}" in settings.read_text(encoding="utf-8")
        assert (
            b"game.language=zh-Hant" in settings.read_bytes()
            and b"future.key=kept" in settings.read_bytes()
        )
    hold = runtime / "hold"
    hold.touch()
    with subprocess.Popen(
        [binary, "--play"], cwd=home, env=dict(env, RECOMPLAUNCHER="1")
    ) as managed:
        try:
            event = wait_for_start(marker, time.monotonic() + 15)
            assert Path(event["user"]) == user and managed.poll() is None
        finally:
            hold.unlink()
        assert managed.wait(timeout=15) == 23
    (directory / "generated/main.bin").write_bytes(b"corrupt")
    run("--play", success=False)
    assert not marker.exists()
    print(
        "Standalone native window, verified startup, reopening and damaged release rejection passed"
    )


def windows_manifest_error():
    # Windows follows the first preferred UI language, independent of LC_ALL
    api = ctypes.windll.kernel32
    names = ctypes.create_unicode_buffer(1024)
    count, length = ctypes.c_ulong(), ctypes.c_ulong(len(names))
    if (
        api.GetUserPreferredUILanguages(8, ctypes.byref(count), names, ctypes.byref(length))
        and names.value
    ):
        chinese = names.value.split("-", 1)[0].lower() == "zh"
    else:
        chinese = api.GetUserDefaultUILanguage() & 0x3FF == 4
    return "无法读取" if chinese else "Cannot read"


def main():
    launcher, fixture = [Path(value).resolve() for value in sys.argv[1:]]
    with tempfile.TemporaryDirectory(prefix="nabbit-native-") as name:
        root = Path(name).resolve()
        package = root / "启动器 with spaces"
        package.mkdir()
        binary = package / launcher.name
        shutil.copy2(launcher, binary)
        env = dict(os.environ, PATH=str(root / "empty"))
        app_id = application_id(release_profile(Path(__file__).resolve().parents[1]))
        assert (
            subprocess.check_output([binary, "--print-app-id"], cwd=root, env=env).strip()
            == app_id.encode()
        )
        icon = icon_png(Path(__file__).resolve().parents[1] / "src/common/assets/nabbit.ico")
        if WINDOWS:
            assert ctypes.windll.shell32.ExtractIconExW(str(binary), -1, None, None, 0) == 1
            assert icon in binary.read_bytes()
            shortcut = root / "快捷方式 shortcut.exe"
            shortcut.hardlink_to(binary)
            expected = windows_manifest_error()
            locales = [
                (value, value, value, expected) for value in ("zh_CN.UTF-8", "en_US.UTF-8", "")
            ]
        else:
            shortcut = root / "shortcut"
            shortcut.symlink_to(binary)
            assert subprocess.check_output([shortcut, "--print-icon"], cwd=root, env=env) == icon
            locales = (
                ("zh_CN.UTF-8", "zh_HK.UTF-8", "C", "Cannot read"),
                ("en_GB.UTF-8", "zh_TW.UTF-8", "", "无法读取"),
                ("zh_CN.UTF-8", "fr_FR.UTF-8", "", "Cannot read"),
                ("zh-Hant", "", "", "无法读取"),
                ("", "", "", "Cannot read"),
            )
            if not env.get("DISPLAY") and not env.get("WAYLAND_DISPLAY"):
                env["SDL_VIDEO_DRIVER"] = "dummy"
        for language, messages, overall, expected in locales:
            locale = dict(env, LANG=language, LC_MESSAGES=messages, LC_ALL=overall)
            result = subprocess.run(
                [shortcut, "--verify-package"],
                cwd=root,
                env=locale,
                capture_output=True,
                timeout=10,
            )
            assert result.returncode == 1 and expected.encode() in result.stderr, result.stderr
        env["SDL_RENDER_DRIVER"] = "software"
        if WINDOWS:
            subprocess.run(
                [shortcut, "--check-window"],
                cwd=root,
                check=True,
                timeout=45,
                env=dict(env, NABBIT_USER_DIR=str(root / "shortcut-user")),
            )
        check_direct_play(binary if WINDOWS else shortcut, fixture, root, env)
        assert {p.name for p in package.iterdir()} == {launcher.name}


if __name__ == "__main__":
    main()
