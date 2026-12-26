"""Attach verified project sources and third-party notices to a native launcher."""

import argparse
import hashlib
import io
import json
from pathlib import Path
import struct
import subprocess
import zipfile

from nabbit_tools.bundle_build import bundle_identity, package_source, source_entries
from nabbit_tools.graphics_sdk import ABI, SOURCE_FILES
from nabbit_tools.preparation import fingerprint
from nabbit_tools.process import PreparationError


NAMES = {"windows": "NabbitLauncher-windows-x86_64.exe", "linux": "NabbitLauncher-linux-x86_64"}
FOOTER = struct.Struct("<64sQ8s")
MAGIC = b"NABBIT01"
LIMIT = 96 * 1024 * 1024


def digest(data):
    return hashlib.sha256(data).hexdigest()


def notices(source, sdl, toolchain, system, nstool_sources):
    files = {
        "Nabbit": source / "LICENSE",
        "SDL3": sdl / "LICENSE.txt",
        "SDL3 HIDAPI": sdl / "src/hidapi/LICENSE-bsd.txt",
        "SDL3 YUV": sdl / "src/video/yuv2rgb/LICENSE",
    }
    for path in sorted((source / "third_party").rglob("*")):
        if path.name.startswith(("LICENSE", "NOTICE")) and path.is_file():
            files[path.relative_to(source).as_posix()] = path
    for name in ("nstool_src", "fmt", "lz4", "mbedtls", "toolchain"):
        files["NSTool / " + name] = (
            nstool_sources / (name + "-src") / ("LICENSE.rst" if name == "fmt" else "LICENSE")
        )
    files["Mbed TLS / Apache 2.0"] = nstool_sources / "mbedtls-src/apache-2.0.txt"
    if toolchain:
        root = toolchain / "x86_64-w64-mingw32/share/mingw32"
        files.update(
            {
                "LLVM and libc++": toolchain / "LICENSE.TXT",
                "MinGW-w64 runtime": root / "COPYING.MinGW-w64-runtime.txt",
                "winpthreads": root / "COPYING.winpthreads.txt",
            }
        )
    else:
        for package in ("libssl3t64", "zlib1g", "libzstd1", "libjitterentropy3-dev", "libcurl4t64"):
            files[package] = system / "doc" / package / "copyright"
        files["Apache License 2.0"] = system / "common-licenses/Apache-2.0"
    lines = [
        "Nabbit Launcher\n\nThird-party notices for the executable and embedded source.",
        "The launcher includes SDL3, Dear ImGui, Noto Sans CJK SC subsets, nlohmann/json and miniz. "
        "Nabbit modifications and source provenance are documented in the embedded source tree.",
        "Additional tools are acquired from their upstream distributors on first preparation. "
        "Their notices stay with the tools in the local cache.",
    ]
    for name, path in files.items():
        lines.append(f"---- {name} ----\n\n{path.read_text(encoding='utf-8').strip()}")
    return ("\n\n".join(lines) + "\n").encode("utf-8")


def runtime_files(platform):
    # Only the installer, compiler options and target SDK rules build the cached tools
    common = (
        "tools/setup_launcher.py",
        "tools/nabbit_tools/host.py",
        "tools/nabbit_tools/graphics_sdk.py",
    )
    if platform == "windows":
        extra = (
            "tools/export_graphics_sdk.py",
            "cmake/graphics/CMakeLists.txt",
            "cmake/toolchains/llvm-mingw.cmake",
        )
    else:
        extra = ("tools/nabbit_tools/cache_linux.py", "tools/nabbit_tools/bundle_linux.py")
    return (*common, *extra, *("cmake/" + name for name in SOURCE_FILES[platform.capitalize()]))


def runtime_key(platform, files, downloads):
    inputs = {name: files["source/" + name]["sha256"] for name in runtime_files(platform)}
    pins = {name: item["sha256"] for name, item in downloads.items()}
    return fingerprint({"abi": ABI[platform.capitalize()], "inputs": inputs, "downloads": pins})


def build_payload(source, platform, identity, licenses, nstool):
    pins = json.loads((source / "tools/launcher_dependencies.json").read_text(encoding="utf-8"))
    downloads = pins[platform]
    files = {}
    output = io.BytesIO()
    with zipfile.ZipFile(output, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as archive:

        def add(name, data):
            files[name] = {"size": len(data), "sha256": digest(data)}
            archive.writestr(name, data)

        for path, data in source_entries(source):
            add("source/" + path.as_posix(), (source / path).read_bytes() if data is None else data)
        for name in ("launcher.md", "settings.md", "saves.md"):
            add(name, (source / "docs" / name).read_bytes())
        add("THIRD-PARTY.txt", licenses)
        add("runtime/nstool" + (".exe" if platform == "windows" else ""), nstool)
        key = runtime_key(platform, files, downloads)
        # Accept earlier package layouts only for the matching installation recipe
        legacy = json.loads(
            (source / "tools/launcher_legacy_runtimes.json").read_text(encoding="utf-8")
        )
        manifest = dict(
            schema=2, platform=platform, runtime=key, downloads=downloads, files=files, **identity
        )
        if key in legacy:
            manifest["legacy_runtimes"] = legacy[key]
        archive.writestr("bundle.json", json.dumps(manifest, sort_keys=True).encode())
    return output.getvalue()


def pack(binary, payload):
    data = binary + payload
    if len(data) + FOOTER.size > LIMIT:
        raise PreparationError("Single-file launcher exceeds its size limit")
    return data + FOOTER.pack(digest(data).encode(), len(payload), MAGIC)


def inspect_launcher(path, platform):
    if not FOOTER.size < path.stat().st_size <= LIMIT:
        raise PreparationError("Invalid launcher size")
    data = path.read_bytes()
    sha, size, magic = FOOTER.unpack(data[-FOOTER.size :])
    body = data[: -FOOTER.size]
    signature = b"MZ" if platform == "windows" else b"\x7fELF"
    if (
        magic != MAGIC
        or not body.startswith(signature)
        or not 0 < size < len(body)
        or digest(body).encode() != sha
    ):
        raise PreparationError("Invalid launcher executable or payload digest")
    with zipfile.ZipFile(io.BytesIO(body[-size:])) as archive:
        manifest = json.loads(archive.read("bundle.json"))
        files = manifest["files"]
        if (
            manifest["schema"] != 2
            or manifest["platform"] != platform
            or len(archive.namelist()) != len(files) + 1
            or not manifest["downloads"]
            or not {
                "source/CMakeLists.txt",
                "source/tools/prepare_game.py",
                "source/tools/setup_launcher.py",
                "runtime/nstool" + (".exe" if platform == "windows" else ""),
                "THIRD-PARTY.txt",
            }
            <= files.keys()
        ):
            raise PreparationError("Incomplete launcher payload")
        for name, entry in files.items():
            if archive.getinfo(name).file_size != entry["size"] or entry["size"] > 32 * 1024**2:
                raise PreparationError("Invalid payload file size")
            if digest(archive.read(name)) != entry["sha256"]:
                raise PreparationError("Invalid payload file digest")
    return manifest


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--launcher", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--sdl-source", type=Path, required=True)
    parser.add_argument("--nstool", type=Path, required=True)
    parser.add_argument("--nstool-sources", type=Path, required=True)
    parser.add_argument("--toolchain", type=Path, help="LLVM-MinGW root for a Windows build")
    parser.add_argument("--system", type=Path, default=Path("/usr/share"))
    parser.add_argument("--release", help="nightly or a vMAJOR.MINOR.PATCH tag")
    parser.add_argument("--allow-dirty", action="store_true")
    args = parser.parse_args()
    try:
        platform = "windows" if args.toolchain else "linux"
        args.output = args.output.resolve() / NAMES[platform]
        source = package_source(args)
        identity = bundle_identity(source, args.release, args.allow_dirty)
        licenses = notices(
            source, args.sdl_source, args.toolchain, args.system, args.nstool_sources
        )
        backend = args.nstool.read_bytes()
        if not backend.startswith(b"MZ" if args.toolchain else b"\x7fELF"):
            raise PreparationError("NSTool must match the launcher platform")
        payload = build_payload(source, platform, identity, licenses, backend)
        args.output.parent.mkdir(parents=True, exist_ok=True)
        with args.output.open("xb") as stream:
            stream.write(pack(args.launcher.read_bytes(), payload))
        args.output.chmod(0o755)
        manifest = inspect_launcher(args.output, platform)
        print(
            json.dumps(
                {
                    "package": str(args.output),
                    **identity,
                    "files": len(manifest["files"]),
                    "bytes": args.output.stat().st_size,
                }
            )
        )
    except (OSError, ValueError, PreparationError, subprocess.SubprocessError) as error:
        parser.exit(1, f"Launcher package: {error}\n")


if __name__ == "__main__":
    main()
