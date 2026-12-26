"""Define the single-file trailer, validate payloads and identify cached tools."""

import hashlib
import io
import json
import struct
import zipfile

from nabbit_tools.graphics_sdk import ABI, SOURCE_FILES
from nabbit_tools.preparation import fingerprint
from nabbit_tools.process import PreparationError


NAMES = {"windows": "NabbitLauncher-windows-x86_64.exe", "linux": "NabbitLauncher-linux-x86_64"}
FOOTER = struct.Struct("<64sQ8s")
MAGIC = b"NABBIT01"
LIMIT = 96 * 1024 * 1024


def digest(data):
    return hashlib.sha256(data).hexdigest()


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
