"""Validate a relocatable graphics SDK against the source and compiler."""

from pathlib import Path, PurePosixPath
import re

from .host import WINDOWS
from .preparation import atomic_json, file_digest, fingerprint, read_json
from .process import PreparationError


HOST = "Windows" if WINDOWS else "Linux"
ABI = {"Windows": "x86_64-w64-mingw32-ucrt", "Linux": "x86_64-linux-gnu"}
SOURCE_FILES = {
    "Windows": ("GraphicsDependencies.cmake", "SDLSource.cmake", "VulkanHeaders.cmake"),
    "Linux": ("LinuxGraphics.cmake", "PortableGraphics.cmake"),
}
LINUX_LIBRARIES = (
    "libSDL3.so.0",
    "libshaderc.so.1",
    "libvulkan.so.1",
    "libcrypto.so.3",
    "libpangocairo-1.0.so.0",
    "libpango-1.0.so.0",
    "libcairo.so.2",
    "libharfbuzz.so.0",
    "libgobject-2.0.so.0",
    "libglib-2.0.so.0",
)
COMMON = {
    "include/SDL3/SDL.h",
    "include/shaderc/shaderc.h",
    "include/vulkan/vulkan.h",
    "licenses/SDL3.txt",
    "licenses/shaderc.txt",
}
REQUIRED = {
    "Windows": COMMON
    | {
        "lib/libSDL3.a",
        "lib/libshaderc_combined.a",
        "lib/cmake/SDL3/SDL3Config.cmake",
        "licenses/glslang.txt",
        "licenses/SPIRV-Tools.txt",
        "licenses/SPIRV-Headers.txt",
        "licenses/Vulkan-Headers.txt",
    },
    "Linux": COMMON
    | {
        "include/openssl/evp.h",
        "include/cairo/cairo.h",
        "include/glib-2.0/glibconfig.h",
        "include/pango-1.0/pango/pangocairo.h",
        "include/harfbuzz/hb.h",
        *("lib/" + name for name in LINUX_LIBRARIES),
    },
}


def source_identity(source, target=HOST):
    return {name: file_digest(Path(source) / "cmake" / name) for name in SOURCE_FILES[target]}


def verify_sdk(directory, source, compiler, check=lambda: None, *, target=HOST):
    directory = Path(directory).resolve()
    manifest = read_json(directory / "graphics-sdk.json")
    if (
        not isinstance(manifest, dict)
        or type(manifest.get("schema")) is not int
        or manifest["schema"] != 1
        or manifest.get("abi") != ABI[target]
        or manifest.get("source") != source_identity(source, target)
        or manifest.get("compiler_sha256") != file_digest(compiler, check)
        or not isinstance(manifest.get("files"), dict)
        or not REQUIRED[target] <= manifest["files"].keys()
    ):
        raise PreparationError("Graphics SDK does not match the pinned dependencies and compiler")
    for name, expected in manifest["files"].items():
        relative = PurePosixPath(name)
        if (
            not name
            or relative.is_absolute()
            or relative.as_posix() != name
            or ".." in relative.parts
            or "\\" in name
            or ":" in name
            or relative.parts[0] not in {"include", "lib", "licenses", "share"}
            or not isinstance(expected, dict)
            or type(expected.get("size")) is not int
            or expected["size"] < 0
            or not re.fullmatch(r"[0-9a-f]{64}", str(expected.get("sha256", "")))
        ):
            raise PreparationError("Invalid graphics SDK inventory")
        path = directory / name
        if (
            path.resolve() != path
            or not path.is_file()
            or path.stat().st_size != expected["size"]
            or file_digest(path, check) != expected["sha256"]
        ):
            raise PreparationError(f"Graphics SDK file is missing or damaged: {name}")
    actual = set()
    for path in directory.rglob("*"):
        check()
        if path.resolve() != path or path.is_symlink():
            raise PreparationError("Graphics SDK cannot contain links")
        if path.is_file() and path != directory / "graphics-sdk.json":
            actual.add(path.relative_to(directory).as_posix())
    if actual != manifest["files"].keys():
        raise PreparationError("Graphics SDK contains unexpected files")
    return fingerprint(manifest)


def write_manifest(root, source, compiler, *, target):
    files = {}
    for path in sorted(root.rglob("*")):
        if path.is_symlink() or path.resolve() != path:
            raise PreparationError("SDK exports cannot contain links")
        if path.is_file():
            files[path.relative_to(root).as_posix()] = {
                "size": path.stat().st_size,
                "sha256": file_digest(path),
            }
    manifest = {
        "schema": 1,
        "abi": ABI[target],
        "source": source_identity(source, target),
        "compiler_sha256": file_digest(compiler),
        "files": files,
    }
    atomic_json(root / "graphics-sdk.json", manifest)
    return verify_sdk(root, source, compiler, target=target)
