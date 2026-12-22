"""Exercise a relocated launcher and its offline compiler without game inputs."""

import os
from pathlib import Path
import subprocess
import sys
import tempfile


def probe(package):
    import tkinter as tk

    source = package / "source"
    sys.path.insert(0, str(source / "tools"))
    from nabbit_tools import i18n
    from launcher import Launcher
    from nabbit_tools.bundle import APP_ICON, LAUNCHER, Bundle
    from nabbit_tools.host import EXE_SUFFIX, WINDOWS
    from nabbit_tools.icon import icon_png
    from nabbit_tools.identity import application_id, release_profile
    from nabbit_tools.launcher import launcher_lock, user_directory
    from nabbit_tools.process import run_command
    from prepare_game import compiler_options

    bundle = Bundle(package)
    bundle.verify()
    app_id = application_id(release_profile(source))
    if not WINDOWS:
        bundle.verify_file(f"source/src/launcher/{app_id}.desktop")
        icon = subprocess.check_output([package / LAUNCHER, "--print-icon"], timeout=5)
        assert icon == icon_png(bundle.verify_file(APP_ICON))
    else:
        assert icon_png(bundle.verify_file(APP_ICON)) in (package / LAUNCHER).read_bytes()
    paths = bundle.paths
    assert Path(sys.executable) == paths["python"]
    assert not any(
        Path(name).suffix.lower() in {".keys", ".xci", ".nsp", ".nca", ".bin"}
        for name in bundle.manifest["files"]
    )
    with launcher_lock():
        root = tk.Tk()
        root.withdraw()
        app = Launcher(root, bundle)
        root.deiconify()
        root.update()
        assert app.play_button["text"] == (
            "开始游戏" if i18n.system_language() == "zh" else "Start Game"
        )
        assert app.language.current() == 0
        assert app.workspace() == user_directory() / "installation"
        assert app.progress.winfo_ismapped() and app.detail.winfo_ismapped()
        app.settings.set("game.language", "zh-Hans")
        assert app.settings.get("game.language") == "zh-Hans"
        data = Path(os.environ["LOCALAPPDATA" if WINDOWS else "XDG_DATA_HOME"])
        assert (data / "Nabbit/settings.ini").is_file()
        app.close()

    build = Path.cwd() / "离线 build"
    targets = [
        "nabbit-runtime-check",
        "nabbit-game-audio",
        "nabbit-game-graphics",
        "nabbit-settings-ui-tests",
        "nabbit-shader-translation-tests",
        "nabbit-shader-gpu-tests",
        "nabbit-kernel-tests",
    ]
    options = compiler_options(source, paths["toolchain"])
    if WINDOWS:
        # Compile the shader probes without a Vulkan driver in the package
        options.append("-DNABBIT_VULKAN_LOADER=")
    commands = [
        [
            paths["cmake"],
            "-S",
            source,
            "-B",
            build,
            "-G",
            "Ninja",
            "-DCMAKE_BUILD_TYPE=Release",
            "-DNABBIT_RUNTIME_TESTS=ON",
            f"-DCMAKE_MAKE_PROGRAM={paths['ninja']}",
            f"-DPython3_EXECUTABLE={paths['python']}",
            f"-DNABBIT_GRAPHICS_SDK={paths['graphics_sdk']}",
            *options,
        ],
        [paths["cmake"], "--build", build, "--parallel", "4", "--target", *targets],
        [build / ("nabbit-shader-translation-tests" + EXE_SUFFIX)],
        [build / ("nabbit-kernel-tests" + EXE_SUFFIX)],
        [
            paths["python"],
            "-B",
            source / "tests/run_settings_ui_test.py",
            build / ("nabbit-settings-ui-tests" + EXE_SUFFIX),
        ],
    ]
    for command in commands:
        run_command(command, cwd=Path.cwd(), output=sys.stdout.write, timeout=600)
    # Running the launcher and tools must not add caches to the package
    bundle.verify()


def main():
    if sys.argv[1:] == ["--probe"]:
        probe(Path(__file__).resolve().parents[2])
        return
    if len(sys.argv) != 2:
        raise SystemExit("Usage: python tests/test_launcher_bundle.py <package directory>")
    package = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(prefix="nabbit-offline-") as temporary:
        home = Path(temporary).resolve()
        data = home / "本地 data"
        if os.name == "nt":
            system = Path(os.environ["SystemRoot"])
            environment = dict(
                SystemRoot=str(system),
                WINDIR=str(system),
                USERPROFILE=str(home),
                APPDATA=str(home / "Roaming"),
                LOCALAPPDATA=str(data),
                TEMP=str(home),
                TMP=str(home),
                PATH=os.pathsep.join(map(str, (system / "System32", system))),
            )
            python = package / "runtime/python/python.exe"
            from test_windows_launcher_bootstrap import check_windows_bootstrap

            check_windows_bootstrap(
                package / "NabbitLauncher.exe", python.parent, home, environment
            )
        else:
            empty = home / "no-tools"
            empty.mkdir()
            environment = {
                name: os.environ[name] for name in ("DISPLAY", "XAUTHORITY") if name in os.environ
            }
            environment.update(
                HOME=str(home),
                XDG_DATA_HOME=str(data),
                LANG="C.UTF-8",
                PATH=str(empty),
                SDL_VIDEO_DRIVER="x11",
                TCL_LIBRARY=str(package / "runtime/tcltk/tcl8.6"),
                TK_LIBRARY=str(package / "runtime/tcltk/tk8.6"),
            )
            python = package / "runtime/python/bin/python3"
        environment.update(PYTHONDONTWRITEBYTECODE="1", PYTHONNOUSERSITE="1")
        subprocess.run(
            [
                python,
                "-I",
                "-B",
                "-X",
                "utf8",
                package / "source/tests" / Path(__file__).name,
                "--probe",
            ],
            cwd=home,
            env=environment,
            check=True,
        )


if __name__ == "__main__":
    main()
