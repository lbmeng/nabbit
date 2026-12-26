"""Materialize a private Ubuntu 26.04 compiler, sysroot and graphics SDK."""

from pathlib import Path
import shutil
import subprocess

from .bundle_linux import ARCH, copy_file, graphics_sdk
from .host import LINUX_ARCHIVE_TOOLS, LINUX_COMPILERS, LINUX_LINKER


def install_linux(archives, runtime, packages, source):
    # The launcher already unpacked the isolated interpreter into this tree
    for name, archive in archives.items():
        if name.startswith(("wheel-", "python3.14-", "libpython3.14-")):
            continue
        subprocess.run(
            ["/usr/bin/dpkg-deb", "-x", archive, packages],
            check=True,
            env={"PATH": "/usr/bin:/bin", "LANG": "C.UTF-8"},
        )
    prefix = packages / "usr"
    python = runtime / "python"
    copy_file(prefix / "bin/python3.14", python / "bin/python3")
    shutil.copytree(
        prefix / "lib/python3.14",
        python / "lib/python3.14",
        ignore=shutil.ignore_patterns("sitecustomize.py", "__pycache__", "turtle.py", "turtledemo"),
    )
    for copyright_file in sorted((prefix / "share/doc").glob("*/copyright")):
        if copyright_file.is_file() and copyright_file.resolve().is_relative_to(packages):
            copy_file(copyright_file, runtime / "licenses" / (copyright_file.parent.name + ".txt"))

    lib = prefix / "lib" / ARCH
    for name in ("libLLVM.so.21.1", "libclang-cpp.so.21.1", "libedit.so.2", "libxml2.so.16"):
        copy_file(lib / name, runtime / "lib" / name)
    llvm = prefix / "lib/llvm-21"
    tools = runtime / "toolchain"
    for name in (*LINUX_COMPILERS, LINUX_LINKER, *LINUX_ARCHIVE_TOOLS):
        program = tools / "bin" / name
        src = "llvm-" + name if name in LINUX_ARCHIVE_TOOLS else name
        copy_file(llvm / "bin" / src, program)
        subprocess.run(
            [prefix / "bin/patchelf", "--force-rpath", "--set-rpath", "$ORIGIN/../../lib", program],
            check=True,
        )
    shutil.copytree(llvm / "lib/clang/21/include", tools / "lib/clang/21/include")

    sysroot = tools / "sysroot"
    shutil.copytree(
        prefix / "include", sysroot / "usr/include", ignore=shutil.ignore_patterns("clang")
    )
    gcc = Path("lib/gcc") / ARCH / "15"
    for name in (
        "crtbegin.o",
        "crtbeginS.o",
        "crtend.o",
        "crtendS.o",
        "libgcc.a",
        "libgcc_eh.a",
        "libgcc_s.so",
        "libstdc++.so",
    ):
        copy_file(prefix / gcc / name, sysroot / "usr" / gcc / name)
    for name in (
        "Scrt1.o",
        "crt1.o",
        "crti.o",
        "crtn.o",
        "libc.so",
        "libc.so.6",
        "libc_nonshared.a",
        "libm.so",
        "libm.so.6",
        "libmvec.so.1",
        "libgcc_s.so.1",
    ):
        copy_file(lib / name, sysroot / "usr/lib" / ARCH / name)
    copy_file(lib / "ld-linux-x86-64.so.2", sysroot / "lib64/ld-linux-x86-64.so.2")
    graphics_sdk(prefix, runtime / "graphics-sdk", source, tools / "bin" / LINUX_COMPILERS[0])
