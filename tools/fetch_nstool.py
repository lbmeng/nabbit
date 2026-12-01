"""Explicitly download and checksum the pinned external NSTool executable."""

import argparse
import hashlib
import io
import json
from pathlib import Path
import platform
import sys
import urllib.request
import zipfile

from nabbit_tools.nstool import Nstool
from nabbit_tools.package import ImportFailure

ASSETS = {
    "linux-x64": (
        "ubuntu_x86_64",
        "nstool",
        "2ab1d484d79199d1bb428cb920a49cece0ae4d7129c80120eaf48b7361785351",
    ),
    "windows-x64": (
        "win_x64",
        "nstool.exe",
        "34659dc47249a3c00f7fc88a11f4e5ba14dfbec0a6a96b4f3f71368a7e1c9374",
    ),
}


def host_platform():
    if platform.machine().lower() not in ("x86_64", "amd64"):
        raise ImportFailure("automatic backend download supports only x64 hosts")
    if sys.platform == "win32":
        return "windows-x64"
    if sys.platform.startswith("linux"):
        return "linux-x64"
    raise ImportFailure("specify --platform linux-x64 or windows-x64")


def fetch(destination: Path, target: str) -> Path:
    suffix, name, expected = ASSETS[target]
    destination = Path(destination).absolute()
    destination.mkdir(mode=0o700)
    url = (
        f"https://github.com/jakcron/nstool/releases/download/v{Nstool.VERSION}/"
        f"nstool-v{Nstool.VERSION}-{suffix}.zip"
    )
    with urllib.request.urlopen(url, timeout=60) as response:
        archive = response.read(8 * 1024 * 1024 + 1)
    if len(archive) > 8 * 1024 * 1024 or hashlib.sha256(archive).hexdigest() != expected:
        raise ImportFailure("NSTool download failed the pinned SHA-256 check")
    with zipfile.ZipFile(io.BytesIO(archive)) as package:
        if package.namelist() != [name] or package.getinfo(name).file_size > 16 * 1024 * 1024:
            raise ImportFailure("NSTool archive has an unexpected layout")
        binary = package.read(name)
    output = destination / name
    with output.open("xb") as file:
        file.write(binary)
    output.chmod(0o700)
    (destination / "source.json").write_text(
        json.dumps(
            {
                "version": Nstool.VERSION,
                "url": url,
                "archive_sha256": expected,
                "executable_sha256": hashlib.sha256(binary).hexdigest(),
                "license": "https://github.com/jakcron/nstool/blob/v1.9.2/LICENSE",
            },
            indent=2,
        )
        + "\n",
        encoding="utf-8",
        newline="\n",
    )
    return output


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--out", type=Path, required=True, help="new directory under your task scratch workspace"
    )
    parser.add_argument("--platform", choices=ASSETS)
    args = parser.parse_args()
    try:
        print(fetch(args.out, args.platform or host_platform()))
        return 0
    except (OSError, ImportFailure, zipfile.BadZipFile) as error:
        print(f"fetch-nstool: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
