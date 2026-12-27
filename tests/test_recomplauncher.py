"""Check the actual Windows ZIP or extracted Linux AppImage without game data."""

import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import zipfile

from recomp_profile import arguments, check_desktop_entry, profile
from test_launcher_headless import make_release
from build_recomplauncher import NAMES, PACKAGES, PROFILE, ROOT
from nabbit_tools.host import GAME, WINDOWS
from nabbit_tools.icon import icon_png
from nabbit_tools.identity import application_id, desktop_entry, profile_bytes
from nabbit_tools.preparation import file_digest, read_json


def unpack(archive, home, app_id):
    if WINDOWS:
        with zipfile.ZipFile(archive) as package:
            assert sorted(package.namelist()) == sorted([PROFILE, NAMES["windows"]])
            package.extractall(home)
        return home / NAMES["windows"]

    subprocess.run([archive, "--appimage-extract"], cwd=home, check=True, timeout=60)
    folder = home / "squashfs-root"
    assert (folder / "AppRun").samefile(folder / "usr/bin/NabbitLauncher")
    assert os.access(folder / "AppRun", os.X_OK)
    icon = folder / (app_id + ".png")
    assert (folder / ".DirIcon").samefile(icon)
    assert icon.read_bytes() == icon_png(ROOT / "src/common/assets/nabbit.ico")
    desktop = folder / (app_id + ".desktop")
    check_desktop_entry(desktop, app_id)
    assert desktop.read_bytes() == desktop_entry(ROOT, app_id)
    assert (folder / "AppImage-LICENSE.txt").read_bytes() == (
        ROOT / "third_party/appimage/LICENSE.txt"
    ).read_bytes()
    return folder / "AppRun"


def exercise(program, fixture, document):
    data = program.parent / "recompdata"
    assert not data.exists()
    data.mkdir()
    env = dict(
        os.environ,
        RECOMPLAUNCHER="1",
        RECOMPLAUNCHER_DATA=str(data),
        NABBIT_OFFLINE="1",
        SDL_RENDER_DRIVER="software",
    )
    env.pop("APPIMAGE", None)
    env.pop("APPDIR", None)

    def run(*args, expected=0):
        result = subprocess.run(
            [program, *args], cwd=program.parent, capture_output=True, env=env, timeout=45
        )
        assert result.returncode == expected, (args, result.returncode, result.stderr)
        return result

    run("--verify-package")
    run("--check-window")
    assert Path(run("--cache-dir").stdout.decode("utf-8").strip()) == data / "cache/launcher-v1"
    game = data.parent / "missing game.xci"
    problem = run(*arguments(document, "prepare", game=game), expected=2)
    assert b"wrong-input game " in problem.stderr
    workspace = data / "installation"
    make_release(workspace, fixture)
    (done,) = document["prepare"]["done"]
    (workspace / "next-build.json").rename(Path(done.replace("{data}", str(data))))
    run(*arguments(document, "start"), expected=23)
    event = read_json(workspace / "runtime/started.json")
    assert Path(event["exe"]).samefile(workspace / "releases/test" / GAME)
    assert Path(event["user"]).samefile(data / "user")
    assert not (data / "cache").exists()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("launcher", type=Path)
    parser.add_argument("fixture", type=Path)
    parser.add_argument("--schema", type=Path)
    parser.add_argument("--github-output", type=Path)
    args = parser.parse_args()
    document = profile()
    if args.schema:
        import jsonschema

        jsonschema.validate(document, json.loads(args.schema.read_text(encoding="utf-8")))
    platform = "windows" if WINDOWS else "linux"
    launcher = args.launcher.resolve()
    assert launcher.name == NAMES[platform]
    archive = launcher.with_name(PACKAGES[platform])
    hashes = f"{file_digest(launcher)} {file_digest(archive)}"
    with tempfile.TemporaryDirectory(prefix="rl-check-") as tmp:
        home = Path(tmp).resolve() / "移动 Recomp Library"
        home.mkdir()
        app_id = application_id(document)
        program = unpack(archive, home, app_id)
        assert (
            subprocess.check_output([program, "--print-app-id"], timeout=15).strip()
            == app_id.encode()
        )
        assert file_digest(program) == file_digest(launcher)
        assert (program.parent / PROFILE).read_bytes() == profile_bytes(document)
        assert (program.name if WINDOWS else archive.name) in document["start"]["program"]
        exercise(program, args.fixture.resolve(), document)
    if args.github_output:
        with args.github_output.open("a", encoding="utf-8", newline="\n") as output:
            output.write(f"hashes={hashes}\n")
    print(f"Verified {archive.name}, its profile, the original launcher and managed play")


if __name__ == "__main__":
    main()
