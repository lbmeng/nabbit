"""Assemble a relocatable Windows launcher with pinned offline build inputs."""

import argparse
from pathlib import Path
import shutil
import subprocess

from nabbit_tools.bundle import LAUNCHER, PATHS
from nabbit_tools.bundle_build import (
    NSTOOL_REVISION,
    copy_tree,
    finish_bundle,
    package_source,
    stage_source,
    version,
)
from nabbit_tools.graphics_sdk import verify_sdk
from nabbit_tools.host import WINDOWS_COMPILERS
from nabbit_tools.process import PreparationError


VERSIONS = {
    "python": "3.14.10",
    "cmake": "4.5.1",
    "ninja": "1.13.2.git.kitware.jobserver-pipe-1",
    "capstone": "5.0.9",
    "lz4": "4.4.5",
    "llvm_mingw": "20261117",
    "cryptography": "46.0.5",
    "cffi": "2.1.1",
    "pycparser": "3.12",
    "nstool_source": NSTOOL_REVISION,
}


def build(args):
    source = package_source(args)
    if version([args.python_home / "python.exe", "--version"]) != "Python " + VERSIONS["python"]:
        raise PreparationError("Unexpected Python version")
    if (
        version([args.cmake_root / "bin/cmake.exe", "--version"]).splitlines()[0]
        != "cmake version " + VERSIONS["cmake"]
    ):
        raise PreparationError("Unexpected CMake version")
    if version([args.ninja, "--version"]) != VERSIONS["ninja"]:
        raise PreparationError("Unexpected Ninja version")
    compiler = args.toolchain / "bin" / WINDOWS_COMPILERS[0]
    sdk_identity = verify_sdk(args.graphics_sdk, source, compiler, target="Windows")
    temporary = stage_source(args, source)
    runtime = temporary / "runtime"
    # Only the preparation interpreter needs Python. Exclude development
    # packages and the optional desktop components of a full installation.
    shutil.copytree(
        args.python_home,
        runtime / "python",
        ignore=shutil.ignore_patterns(
            "__pycache__",
            "*.pyc",
            "*.pyo",
            "site-packages",
            "Scripts",
            "Tools",
            "Doc",
            "test",
            "tcl",
            "tcl8*",
            "tk8*",
            "_tkinter*",
            "tkinter",
            "idlelib",
            "turtle.py",
            "turtledemo",
            "pythonw.exe",
            "pythonw.pdb",
            "pythonw_d.exe",
        ),
    )
    for name in ("capstone", "lz4", "cryptography", "cffi", "pycparser"):
        for component in (name, f"{name}-{VERSIONS[name]}.dist-info"):
            copy_tree(
                args.python_packages / component, runtime / "python/Lib/site-packages" / component
            )
    extensions = list(args.python_packages.glob("_cffi_backend*.pyd"))
    if len(extensions) != 1:
        raise PreparationError("The Python packages must contain one matching native cffi backend")
    shutil.copy2(extensions[0], runtime / "python/Lib/site-packages" / extensions[0].name)
    expected = " ".join(
        VERSIONS[name] for name in ("capstone", "lz4", "cryptography", "cffi", "pycparser")
    )
    actual = version(
        [
            temporary / PATHS["python"],
            "-I",
            "-c",
            "import capstone,lz4.block,cryptography,cffi,pycparser; import importlib.metadata as m; "
            "from cryptography.hazmat.primitives.ciphers import Cipher,algorithms,modes; "
            "Cipher(algorithms.AES(bytes(range(32))),modes.XTS(bytes(16))).decryptor().update(bytes(32)); "
            "print(' '.join(m.version(n) for n in ('capstone','lz4','cryptography','cffi','pycparser')))",
        ]
    )
    if actual != expected:
        raise PreparationError("Bundled Python package versions do not match the pinned runtime")
    copy_tree(args.cmake_root, runtime / "cmake")
    for name in ("bin", "include", "lib", "x86_64-w64-mingw32", "share"):
        copy_tree(args.toolchain / name, temporary / PATHS["toolchain"] / name)
    shutil.copy2(args.toolchain / "LICENSE.TXT", temporary / PATHS["toolchain"] / "LICENSE.TXT")
    copy_tree(args.graphics_sdk, temporary / PATHS["graphics_sdk"])
    shutil.copy2(args.ninja, temporary / PATHS["ninja"])
    shutil.copy2(args.nstool, temporary / PATHS["nstool"])
    shutil.copy2(args.launcher, temporary / LAUNCHER)
    shutil.copy2(args.config_library, temporary / PATHS["settings"])
    (temporary / "licenses").mkdir()
    shutil.copy2(args.ninja_license, temporary / "licenses/Ninja.txt")
    finish_bundle(args, source, temporary, VERSIONS, sdk_identity)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in (
        "python-home",
        "python-packages",
        "cmake-root",
        "ninja",
        "ninja-license",
        "toolchain",
        "nstool",
        "nstool-sources",
        "graphics-sdk",
        "launcher",
        "config-library",
        "output",
    ):
        parser.add_argument("--" + name, type=lambda value: Path(value).resolve(), required=True)
    parser.add_argument(
        "--allow-dirty",
        action="store_true",
        help="create a development package from uncommitted inputs",
    )
    parser.add_argument(
        "--release", help="label a clean bundle with nightly or a vMAJOR.MINOR.PATCH tag"
    )
    args = parser.parse_args()
    try:
        build(args)
    except (OSError, PreparationError, subprocess.SubprocessError) as error:
        parser.exit(1, f"Launcher package: {error}\n")


if __name__ == "__main__":
    main()
