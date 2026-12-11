"""Validate a relocatable graphics SDK against the source and compiler."""

from pathlib import Path, PurePosixPath
import re

from .preparation import file_digest, fingerprint, read_json
from .process import PreparationError


REQUIRED = {
    "include/SDL3/SDL.h",
    "include/shaderc/shaderc.h",
    "include/vulkan/vulkan.h",
    "lib/libSDL3.a",
    "lib/libshaderc_combined.a",
    "lib/cmake/SDL3/SDL3Config.cmake",
    "licenses/SDL3.txt",
    "licenses/shaderc.txt",
    "licenses/glslang.txt",
    "licenses/SPIRV-Tools.txt",
    "licenses/SPIRV-Headers.txt",
    "licenses/Vulkan-Headers.txt",
}


def source_identity(source):
    return {
        name: file_digest(Path(source) / "cmake" / name)
        for name in ("GraphicsDependencies.cmake", "VulkanHeaders.cmake")
    }


def verify_sdk(directory, source, compiler, check=lambda: None):
    directory = Path(directory).resolve()
    manifest = read_json(directory / "graphics-sdk.json")
    if (
        not isinstance(manifest, dict)
        or type(manifest.get("schema")) is not int
        or manifest["schema"] != 1
        or manifest.get("abi") != "x86_64-w64-mingw32-ucrt"
        or manifest.get("source") != source_identity(source)
        or manifest.get("compiler_sha256") != file_digest(compiler, check)
        or not isinstance(manifest.get("files"), dict)
        or not REQUIRED <= manifest["files"].keys()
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
