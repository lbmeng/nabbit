"""Archive a verified offline launcher and optionally extract it for testing."""

import argparse
from pathlib import Path
import shutil
import tarfile
import zipfile

from nabbit_tools.bundle import Bundle
from nabbit_tools.host import WINDOWS
from nabbit_tools.process import PreparationError


WINDOWS_ROOT = "Nabbit-windows-x86_64"
LINUX_ROOT = "Nabbit-linux-x86_64"
WINDOWS_ARCHIVE = WINDOWS_ROOT + ".zip"
LINUX_ARCHIVE = LINUX_ROOT + ".tar.gz"


def archive_launcher(package, output):
    bundle = Bundle(package)
    bundle.verify()
    if output.resolve().is_relative_to(bundle.root):
        raise PreparationError("Write the archive outside the launcher package")
    output.mkdir(parents=True, exist_ok=True)
    names = ["bundle.json", *sorted(bundle.manifest["files"])]
    if WINDOWS:
        archive = output / WINDOWS_ARCHIVE
        with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED, strict_timestamps=False) as stream:
            for name in names:
                stream.write(bundle.root / name, f"{WINDOWS_ROOT}/{name}")
    else:
        archive = output / LINUX_ARCHIVE
        with tarfile.open(archive, "w:gz", compresslevel=6, dereference=True) as stream:
            for name in names:
                stream.add(bundle.root / name, f"{LINUX_ROOT}/{name}", recursive=False)
    return archive


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("package", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--extract-to", type=Path, help="test the archive in a new directory")
    args = parser.parse_args()
    try:
        archive = archive_launcher(args.package, args.output)
        if args.extract_to:
            args.extract_to.mkdir(parents=True)
            shutil.unpack_archive(archive, args.extract_to)
    except (OSError, PreparationError, tarfile.TarError, zipfile.BadZipFile) as error:
        parser.exit(1, f"Launcher archive: {error}\n")


if __name__ == "__main__":
    main()
