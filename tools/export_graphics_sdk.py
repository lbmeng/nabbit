"""Export the pinned Windows graphics libraries for offline game compilation."""

import argparse
from pathlib import Path
import shutil
import subprocess
import uuid

from nabbit_tools.graphics_sdk import source_identity, verify_sdk
from nabbit_tools.preparation import atomic_json, file_digest
from nabbit_tools.process import PreparationError


def export(dependencies, headers, output, cmake, compiler, source):
    dependencies, headers, output = (
        Path(path).resolve() for path in (dependencies, headers, output)
    )
    if output.exists():
        raise PreparationError("Choose a new SDK output directory")
    cache = (dependencies / "CMakeCache.txt").read_text(encoding="utf-8")
    configured = next(
        (
            line.split("=", 1)[1]
            for line in cache.splitlines()
            if line.startswith("LLVM_MINGW_ROOT:")
        ),
        None,
    )
    if not configured or file_digest(
        Path(configured) / "bin/x86_64-w64-mingw32-clang.exe"
    ) != file_digest(compiler):
        raise PreparationError("The export compiler does not match the dependency build")
    temporary = output.with_name(output.name + "." + uuid.uuid4().hex + ".tmp")
    temporary.mkdir(parents=True)
    subprocess.run(
        [cmake, "-S", source / "cmake/graphics", "-B", dependencies, "-DSDL_INSTALL=ON"], check=True
    )
    subprocess.run(
        [
            cmake,
            "--build",
            dependencies,
            "--target",
            "SDL3-static",
            "shaderc_combined",
            "--parallel",
            "6",
        ],
        check=True,
    )
    subprocess.run([cmake, "--install", dependencies / "sdl", "--prefix", temporary], check=True)
    shader_headers = dependencies / "_deps/nabbit_shaderc-src/libshaderc/include/shaderc"
    shutil.copytree(shader_headers, temporary / "include/shaderc")
    shutil.copy2(
        dependencies / "shaderc/libshaderc/libshaderc_combined.a",
        temporary / "lib/libshaderc_combined.a",
    )
    for name in ("vulkan", "vk_video"):
        shutil.copytree(headers / name, temporary / "include" / name)
    shutil.copytree(dependencies / "licenses", temporary / "licenses")
    shutil.copy2(headers.parent / "LICENSE.md", temporary / "licenses/Vulkan-Headers.txt")
    files = {}
    for path in sorted(temporary.rglob("*")):
        if path.is_symlink() or path.resolve() != path:
            raise PreparationError("SDK exports cannot contain links")
        if path.is_file():
            files[path.relative_to(temporary).as_posix()] = {
                "size": path.stat().st_size,
                "sha256": file_digest(path),
            }
    manifest = {
        "schema": 1,
        "abi": "x86_64-w64-mingw32-ucrt",
        "source": source_identity(source),
        "compiler_sha256": file_digest(compiler),
        "files": files,
    }
    atomic_json(temporary / "graphics-sdk.json", manifest)
    verify_sdk(temporary, source, compiler)
    temporary.rename(output)
    print(f"Graphics SDK exported to {output}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dependencies", type=Path, required=True)
    parser.add_argument("--vulkan-headers", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--cmake", type=Path, required=True)
    parser.add_argument("--compiler", type=Path, required=True)
    args = parser.parse_args()
    try:
        export(
            args.dependencies,
            args.vulkan_headers,
            args.output,
            args.cmake.resolve(),
            args.compiler.resolve(),
            Path(__file__).resolve().parents[1],
        )
    except (OSError, PreparationError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"Graphics SDK export: {error}\n")


if __name__ == "__main__":
    main()
