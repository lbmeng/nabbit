"""Exercise a relocated launcher and its offline compiler without game inputs."""

import os
from pathlib import Path
import subprocess
import sys
import tempfile


def check_scripts(python, source):
    # The Windows embeddable interpreter ignores PYTHONPATH and the script directory
    for script in (
        "tools/prepare_game.py",
        "tools/import_game.py",
        "tools/import_system_data.py",
        "tools/collect_shaders.py",
        "tools/generate_mii_fallback.py",
        "tools/recompile_game.py",
        "tools/verify_graphics_sdk.py",
        "third_party/mhgu/tools/gen.py",
    ):
        subprocess.run(
            [python, "-I", "-B", "-X", "utf8", source / script, "--help"],
            stdout=subprocess.DEVNULL,
            check=True,
            timeout=45,
        )


def probe(package):
    source = package / "source"
    sys.path.insert(0, str(source / "tools"))
    from nabbit_tools.bundle import APP_ICON, LAUNCHER, Bundle
    from nabbit_tools.host import WINDOWS
    from nabbit_tools.icon import icon_png
    from nabbit_tools.identity import application_id, release_profile

    bundle = Bundle(package)
    bundle.verify()
    app_id = application_id(release_profile(source))
    assert (
        subprocess.check_output([package / LAUNCHER, "--print-app-id"], timeout=5).strip()
        == app_id.encode()
    )
    if not WINDOWS:
        bundle.verify_file(f"source/src/launcher/{app_id}.desktop")
        icon = subprocess.check_output([package / LAUNCHER, "--print-icon"], timeout=5)
        assert icon == icon_png(bundle.verify_file(APP_ICON))
    else:
        assert icon_png(bundle.verify_file(APP_ICON)) in (package / LAUNCHER).read_bytes()
    assert not any(
        Path(name).suffix.lower() in {".keys", ".xci", ".nsp", ".nca", ".bin"}
        for name in bundle.manifest["files"]
    )
    assert not any(
        "tcltk" in Path(name).parts
        or Path(name).name.lower().startswith(("_tkinter", "tk8", "tcl8", "pythonw.exe"))
        for name in bundle.manifest["files"]
    )
    exercise(source, bundle.paths, package)
    bundle.verify()


def exercise(source, paths, package=None):
    import importlib.util
    from nabbit_tools.host import EXE_SUFFIX, WINDOWS, compiler_options
    from nabbit_tools.process import run_command

    assert Path(sys.executable) == paths["python"]
    check_scripts(paths["python"], source)
    assert importlib.util.find_spec("tkinter") is None
    assert importlib.util.find_spec("_tkinter") is None

    build = Path.cwd() / "离线 build"
    targets = [
        "nabbit-launcher-preparation-tests",
        "nabbit-launcher",
        "nabbit-launcher-fixture",
        "nabbit-launcher-ui-tests",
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
    elif not package:
        # The installed game uses these libraries after the SDK cache is removed
        options.append("-DCMAKE_BUILD_RPATH=$ORIGIN/lib")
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
        [build / ("NabbitLauncher" + EXE_SUFFIX), "--check-window"],
        [build / ("nabbit-launcher-ui-tests" + EXE_SUFFIX)],
        [build / ("nabbit-launcher-ui-tests" + EXE_SUFFIX), "zh-Hant"],
        [build / ("nabbit-shader-translation-tests" + EXE_SUFFIX)],
        [build / ("nabbit-kernel-tests" + EXE_SUFFIX)],
        [
            paths["python"],
            "-B",
            source / "tests/run_settings_ui_test.py",
            build / ("nabbit-settings-ui-tests" + EXE_SUFFIX),
        ],
    ]
    if not package:
        for language in ("en", "zh-Hant"):
            commands.append(
                [build / ("nabbit-launcher-ui-tests" + EXE_SUFFIX), language, "--single"]
            )
    for command in commands:
        run_command(command, cwd=Path.cwd(), output=sys.stdout.write, timeout=600)
    run_command(
        [
            build / ("nabbit-launcher-preparation-tests" + EXE_SUFFIX),
            "--package" if package else "--single",
        ],
        cwd=package or Path.cwd(),
        output=sys.stdout.write,
        timeout=240,
    )


def main():
    if len(sys.argv) == 3 and sys.argv[1] == "--runtime":
        source = Path(__file__).resolve().parents[1]
        sys.path.insert(0, str(source / "tools"))
        from nabbit_tools.bundle import PATHS

        runtime = Path(sys.argv[2])
        exercise(source, {key: runtime.parent / name for key, name in PATHS.items()})
        return
    if sys.argv[1:] == ["--probe"]:
        probe(Path(__file__).resolve().parents[2])
        return
    if len(sys.argv) != 2:
        raise SystemExit("Usage: python tests/test_launcher_bundle.py <package directory>")
    from test_launcher_bootstrap import check_direct_play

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
            launcher = package / "NabbitLauncher.exe"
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
            )
            launcher = package / "NabbitLauncher"
            python = package / "runtime/python/bin/python3"
        environment.update(
            PYTHONDONTWRITEBYTECODE="1", PYTHONNOUSERSITE="1", SDL_RENDER_DRIVER="software"
        )
        subprocess.run(
            [launcher, "--verify-package"], cwd=home, env=environment, check=True, timeout=180
        )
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
        fixture = home / "离线 build" / ("nabbit-launcher-fixture" + launcher.suffix)
        interpreter = package / "runtime/python"
        parked = package / "runtime/python-unavailable"
        interpreter.rename(parked)
        try:
            check_direct_play(launcher, fixture, home, environment)
        finally:
            parked.rename(interpreter)
        subprocess.run(
            [launcher, "--verify-package"], cwd=home, env=environment, check=True, timeout=180
        )
        print("Relocated launcher and direct play passed with Python removed")


if __name__ == "__main__":
    main()
