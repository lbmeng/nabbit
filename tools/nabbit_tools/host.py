"""Native filenames and compiler options shared by the launcher, preparation worker and releases."""

import os

WINDOWS = os.name == "nt"
EXE_SUFFIX = ".exe" if WINDOWS else ""
LIB_SUFFIX = ".dll" if WINDOWS else ".so"
GAME = "nabbit-game" + EXE_SUFFIX
DECODER = "nabbit-yaz0" + LIB_SUFFIX
CONFIG_LIBRARY = "runtime/nabbit-config" + LIB_SUFFIX
MINGW_CC = "x86_64-w64-mingw32-clang"
WINDOWS_COMPILERS = (MINGW_CC + ".exe", MINGW_CC + "++.exe")
LINUX_COMPILERS = ("clang", "clang++")
COMPILERS = WINDOWS_COMPILERS if WINDOWS else LINUX_COMPILERS
LINUX_LINKER = "ld.lld"
LINUX_ARCHIVE_TOOLS = ("ar", "ranlib")


def compiler_options(source, root):
    if WINDOWS:
        return [
            "-DCMAKE_EXE_LINKER_FLAGS=-static",
            f"-DCMAKE_TOOLCHAIN_FILE={source / 'cmake/toolchains/llvm-mingw.cmake'}",
            f"-DLLVM_MINGW_ROOT={root}",
        ]
    arguments = [
        f"-DCMAKE_C_COMPILER={root / 'bin' / COMPILERS[0]}",
        f"-DCMAKE_CXX_COMPILER={root / 'bin' / COMPILERS[1]}",
    ]
    if (root / "sysroot").is_dir():
        arguments += [
            f"-DCMAKE_SYSROOT={root / 'sysroot'}",
            f"-DCMAKE_AR={root / 'bin/ar'}",
            f"-DCMAKE_RANLIB={root / 'bin/ranlib'}",
            "-DCMAKE_EXE_LINKER_FLAGS=-fuse-ld=lld",
            "-DCMAKE_SHARED_LINKER_FLAGS=-fuse-ld=lld",
        ]
    return arguments
