"""Wrap a verified standalone launcher for RecompLauncher's release scanner."""

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import urllib.request
import zipfile

from build_single_launcher import NAMES, digest, inspect_launcher
from nabbit_tools.icon import icon_png
from nabbit_tools.identity import (
    DESKTOP_TEMPLATE,
    PROFILE,
    application_id,
    desktop_entry,
    profile_bytes,
    release_profile,
)
from nabbit_tools.process import PreparationError


ROOT = Path(__file__).resolve().parents[1]
PACKAGES = {
    "windows": Path(NAMES["windows"]).with_suffix(".zip").name,
    "linux": NAMES["linux"] + ".AppImage",
}
RUNTIME_URL = "https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64"
RUNTIME_SHA256 = "2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d"


def appimage_runtime(path):
    if path is None:
        with urllib.request.urlopen(RUNTIME_URL, timeout=90) as response:
            data = response.read(2 * 1024 * 1024)
    else:
        data = path.read_bytes()
    if digest(data) != RUNTIME_SHA256:
        raise PreparationError("Unexpected AppImage runtime digest")
    return data


def windows_zip(launcher, profile, output):
    with zipfile.ZipFile(output, "w", zipfile.ZIP_STORED) as archive:
        archive.writestr(zipfile.ZipInfo(launcher.name), launcher.read_bytes())
        archive.writestr(zipfile.ZipInfo(PROFILE), profile)


def linux_appimage(launcher, profile, output, runtime, app_id, desktop):
    prefix = appimage_runtime(runtime)
    app = output.parent / "AppDir"
    program = app / "usr/bin/NabbitLauncher"
    program.parent.mkdir(parents=True)
    shutil.copyfile(launcher, program)
    program.chmod(0o755)
    (app / "AppRun").symlink_to("usr/bin/NabbitLauncher")
    (app / PROFILE).write_bytes(profile)
    (app / (app_id + ".desktop")).write_bytes(desktop)
    icon = app_id + ".png"
    (app / icon).write_bytes(icon_png(ROOT / "src/common/assets/nabbit.ico"))
    (app / ".DirIcon").symlink_to(icon)
    shutil.copyfile(ROOT / "third_party/appimage/LICENSE.txt", app / "AppImage-LICENSE.txt")
    for path in (app, *app.rglob("*")):
        if not path.is_symlink():
            path.chmod(0o755 if path.is_dir() or path == program else 0o644)

    # The launcher unpacks the image and runs AppRun without a FUSE mount
    image = output.parent / "root.squashfs"
    env = os.environ.copy()
    env.pop("SOURCE_DATE_EPOCH", None)
    subprocess.run(
        [
            "mksquashfs",
            app,
            image,
            "-noappend",
            "-all-root",
            "-no-xattrs",
            "-no-progress",
            "-mkfs-time",
            "0",
            "-all-time",
            "0",
            "-comp",
            "gzip",
            "-processors",
            "2",
        ],
        check=True,
        env=env,
    )
    with output.open("xb") as stream, image.open("rb") as data:
        stream.write(prefix)
        shutil.copyfileobj(data, stream)
    output.chmod(0o755)


def build(launcher, runtime=None):
    platform = next((os_name for os_name, name in NAMES.items() if name == launcher.name), None)
    if not platform:
        raise PreparationError("Expected a standalone Nabbit release filename")
    manifest = inspect_launcher(launcher, platform)
    doc = release_profile(ROOT)
    profile = profile_bytes(doc)
    if manifest["files"].get("source/" + PROFILE, {}).get("sha256") != digest(profile):
        raise PreparationError(
            "The launcher and the checkout have different RecompLauncher profiles"
        )
    for action in ("prepare", "start"):
        program = NAMES["windows"] if platform == "windows" else PACKAGES["linux"]
        if program not in doc[action]["program"]:
            raise PreparationError(f"Missing {platform} program in {action}")
    destination = launcher.with_name(PACKAGES[platform])
    with tempfile.TemporaryDirectory(prefix="package-", dir=launcher.parent) as temp:
        output = Path(temp) / destination.name
        if platform == "windows":
            windows_zip(launcher, profile, output)
        else:
            app_id = application_id(doc)
            desktop = desktop_entry(ROOT, app_id)
            path = DESKTOP_TEMPLATE.with_name(app_id + ".desktop")
            if manifest["files"].get("source/" + path.as_posix(), {}).get("sha256") != digest(
                desktop
            ):
                raise PreparationError(
                    "The launcher and the checkout have different desktop entries"
                )
            linux_appimage(launcher, profile, output, runtime, app_id, desktop)
        output.replace(destination)
    return destination


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("launcher", type=Path, help="the tested standalone executable")
    parser.add_argument(
        "--runtime", type=Path, help="local copy of the pinned Linux AppImage runtime"
    )
    args = parser.parse_args()
    try:
        print(build(args.launcher.resolve(), args.runtime))
    except (
        OSError,
        KeyError,
        ValueError,
        PreparationError,
        subprocess.CalledProcessError,
        zipfile.BadZipFile,
    ) as e:
        parser.exit(1, f"Cannot package the RecompLauncher download: {e}\n")


if __name__ == "__main__":
    main()
