"""Build a private preparation runtime from the launcher's verified downloads."""

import argparse
import json
import os
from pathlib import Path, PurePosixPath
import shutil
import subprocess
import sys
import tarfile
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parent))

from nabbit_tools.host import COMPILERS, EXE_SUFFIX, WINDOWS
from nabbit_tools.preparation import file_digest
from nabbit_tools.process import PreparationError

SOURCE = Path(__file__).resolve().parents[1]


def checked_file(downloads, item):
    path = downloads / item["sha256"]
    if (
        path.resolve() != path
        or path.stat().st_size != item["size"]
        or file_digest(path) != item["sha256"]
    ):
        raise PreparationError("Invalid dependency: " + item["url"])
    return path


def member(name):
    path = PurePosixPath(name)
    if (
        not path.parts
        or path.is_absolute()
        or ".." in path.parts
        or "\\" in name
        or ":" in name
        or path.as_posix() != name.rstrip("/")
        or any(part.endswith((" ", ".")) for part in path.parts)
    ):
        raise PreparationError("Unsafe archive member")
    return path


def unpack_zip(archive, folder, *, toolchain=False):
    with zipfile.ZipFile(archive) as package:
        for info in package.infolist():
            path = member(info.filename)
            if info.is_dir():
                continue
            if (info.external_attr >> 16) & 0o170000 not in (0, 0o100000):
                raise PreparationError("Expected a regular file in the dependency archive")
            if toolchain:
                # Use only the native x64 toolchain, excluding its separate debugger runtime
                path = PurePosixPath(*path.parts[1:])
                if not path.parts or path.parts[0] not in {
                    "bin",
                    "lib",
                    "include",
                    "share",
                    "LICENSE.TXT",
                    "x86_64-w64-mingw32",
                }:
                    continue
                if path.name.startswith(
                    ("lldb", "liblldb", "libpython", "libffi-", "clangd", "clang-tidy")
                ):
                    continue
            dest = folder / path
            dest.parent.mkdir(parents=True, exist_ok=True)
            with package.open(info) as src, dest.open("xb") as out:
                shutil.copyfileobj(src, out)


def unpack_source(archive, folder):
    with tarfile.open(archive, "r|gz") as package:
        for info in package:
            path = member(info.name)
            if info.isdir():
                continue
            if not info.isfile() or len(path.parts) < 2:
                raise PreparationError("Expected regular files below the source root")
            dest = folder.joinpath(*path.parts[1:])
            dest.parent.mkdir(parents=True, exist_ok=True)
            with package.extractfile(info) as src, dest.open("xb") as out:
                shutil.copyfileobj(src, out)


def install_wheels(wheels, runtime, scratch):
    python = runtime / "python"
    if WINDOWS:
        site = python / "Lib/site-packages"
        (python / "python314._pth").write_text(
            "python314.zip\n.\nLib/site-packages\n", encoding="ascii"
        )
    else:
        site = python / "lib/python3/dist-packages"
    for name, archive in wheels.items():
        if name in ("wheel-ninja", "wheel-cmake"):
            dest = scratch / name
            unpack_zip(archive, dest)
            (info,) = dest.glob("*.dist-info")
            shutil.copytree(info, runtime / "licenses" / info.name)
            if name == "wheel-ninja":
                (binary,) = dest.glob("*.data/scripts/ninja" + EXE_SUFFIX)
                program = runtime / ("ninja" + EXE_SUFFIX)
                shutil.copy2(binary, program)
            else:
                root = runtime / "cmake"
                shutil.copytree(
                    dest / "cmake/data",
                    root,
                    ignore=shutil.ignore_patterns(
                        "cmake-gui.exe", "CMake.qch", "cpack", "cpack.exe"
                    ),
                )
                program = root / "bin" / ("cmake" + EXE_SUFFIX)
            program.chmod(0o755)
        else:
            unpack_zip(archive, site)


def configure(source, build, runtime, options):
    cmake = runtime / "cmake/bin" / ("cmake" + EXE_SUFFIX)
    ninja = runtime / ("ninja" + EXE_SUFFIX)
    python = runtime / "python" / ("python.exe" if WINDOWS else "bin/python3")
    from prepare_game import compiler_options

    toolchain = runtime / "toolchain"
    flags = compiler_options(SOURCE, toolchain)
    subprocess.run(
        [
            cmake,
            "-S",
            source,
            "-B",
            build,
            "-G",
            "Ninja",
            "-DCMAKE_BUILD_TYPE=Release",
            "-DFETCHCONTENT_FULLY_DISCONNECTED=ON",
            f"-DCMAKE_MAKE_PROGRAM={ninja}",
            f"-DPython3_EXECUTABLE={python}",
            *flags,
            *options,
        ],
        check=True,
    )
    return cmake


def shorten_grammar_paths(cmake_file):
    # Long generator commands make CMake write a batch file. cmd.exe can
    # misread UTF-8 paths in that file on a non-UTF-8 Windows desktop.
    original = 'set(GRAMMAR_DIR "${SPIRV_HEADER_INCLUDE_DIR}/spirv/unified1")'
    text = cmake_file.read_text(encoding="utf-8")
    if text.count(original) != 1:
        raise PreparationError("Unexpected SPIRV-Tools grammar rule")
    relative = 'file(RELATIVE_PATH GRAMMAR_DIR "${CMAKE_CURRENT_BINARY_DIR}" "${GRAMMAR_DIR}")'
    cmake_file.write_text(text.replace(original, original + "\n" + relative), encoding="utf-8")


def windows_sdk(archives, runtime, scratch):
    from export_graphics_sdk import export

    build = scratch / "graphics"
    flags = []
    for name, archive in archives.items():
        if name.startswith("nabbit_"):
            path = build / "_deps" / (name + "-src")
            unpack_source(archive, path)
            flags.append(f"-DFETCHCONTENT_SOURCE_DIR_{name.upper()}={path}")
    shorten_grammar_paths(build / "_deps/nabbit_spirv_tools-src/source/CMakeLists.txt")
    cmake = configure(SOURCE / "cmake/graphics", build, runtime, flags)
    export(
        build,
        build / "_deps/nabbit_vulkan_headers-src/include",
        runtime / "graphics-sdk",
        cmake,
        runtime / "toolchain/bin" / COMPILERS[0],
        SOURCE,
    )


def install(downloads, stage):
    pins = json.loads((SOURCE / "tools/launcher_dependencies.json").read_text(encoding="utf-8"))
    archives = {
        name: checked_file(downloads, item)
        for name, item in pins["windows" if WINDOWS else "linux"].items()
    }
    runtime = stage / "runtime"
    scratch = stage / "build"
    (runtime / "licenses").mkdir(parents=True)
    if WINDOWS:
        unpack_zip(archives["llvm-mingw"], runtime / "toolchain", toolchain=True)
    else:
        from nabbit_tools.cache_linux import install_linux

        install_linux(archives, runtime, stage / "packages", SOURCE)
    install_wheels({k: v for k, v in archives.items() if k.startswith("wheel-")}, runtime, scratch)
    python = runtime / "python" / ("python.exe" if WINDOWS else "bin/python3")
    os.environ["PATH"] = os.pathsep.join(
        map(
            str,
            (
                python.parent,
                runtime / "toolchain/bin",
                runtime / "cmake/bin",
                runtime,
                os.environ.get("PATH", ""),
            ),
        )
    )
    subprocess.run(
        [
            python,
            "-I",
            "-B",
            "-c",
            "import capstone, lz4.block, cryptography, cffi, pycparser, _cffi_backend; "
            "from cryptography.hazmat.primitives.ciphers import Cipher",
        ],
        check=True,
    )
    if WINDOWS:
        print("NABBIT_STAGE graphics-sdk", flush=True)
        windows_sdk(archives, runtime, scratch)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("downloads", type=Path)
    args = parser.parse_args()
    install(args.downloads.resolve(), Path.cwd().resolve())
