"""Build the offline x86-64 Linux launcher on Ubuntu 26.04."""

import argparse
import os
from pathlib import Path
import platform
import shutil
import subprocess
import sys

from nabbit_tools.bundle import LAUNCHER, PATHS
from nabbit_tools.bundle_build import (
    NSTOOL_REVISION,
    copy_tree,
    finish_bundle,
    package_source,
    stage_source,
    version,
)
from nabbit_tools.bundle_linux import ARCH, component, copy_file, graphics_sdk
from nabbit_tools.host import LINUX_ARCHIVE_TOOLS, LINUX_COMPILERS, LINUX_LINKER
from nabbit_tools.process import PreparationError


PYTHON = "python3.14"
PACKAGES = {
    "capstone": "5.0.9",
    "lz4": "4.4.5",
    "cffi": "2.1.1",
    "pycparser": "3.12",
    "cryptography": "51.0.1",
}
# These are build tools and Tk dependencies. They never go on the game's
# library path, in particular the desktop Vulkan driver chooses its own LLVM.
PRIVATE_LIBRARIES = {
    "libclang-cpp.so.21.1": "libclang-cpp21",
    "libLLVM.so.21.1": "libllvm21",
    "libedit.so.2": "libedit2",
    "libxml2.so.16": "libxml2-16",
    "libbfd-2.46-system.so": "libbinutils",
    "libsframe.so.3": "libsframe3",
    "libjsoncpp.so.26": "libjsoncpp26",
    "libuv.so.1": "libuv1t64",
    "librhash.so.1": "librhash1",
    "libtk8.6.so": "libtk8.6",
    "libtcl8.6.so": "libtcl8.6",
}
NOTICES = {
    "libc6",
    "libc6-dev",
    "linux-libc-dev",
    "libgcc-15-dev",
    "libstdc++-15-dev",
    "libgcc-s1",
    "libstdc++6",
    "clang-21",
    "lld-21",
    "libclang-common-21-dev",
    "binutils-x86-64-linux-gnu",
    "cmake",
    "cmake-data",
    "ninja-build",
    "python3.14-minimal",
    "libpython3.14-stdlib",
    "libpython3.14-minimal",
    "python3.14-tk",
    *PRIVATE_LIBRARIES.values(),
}


def installed_files(packages, source, destination):
    """Copy only package-owned files, excluding local modules and site configuration."""
    for name in version(["dpkg-query", "-L", *packages]).splitlines():
        path = Path(name)
        if path.is_relative_to(source) and path.is_file() and path.resolve().is_relative_to(source):
            copy_file(path, destination / path.relative_to(source))


def private_program(source, target, runtime):
    copy_file(source, target)
    relative = os.path.relpath(runtime / "lib", target.parent)
    subprocess.run(
        ["patchelf", "--force-rpath", "--set-rpath", "$ORIGIN/" + relative, target], check=True
    )


def install_toolchain(prefix, runtime):
    root = runtime / "toolchain"
    for name in (*LINUX_COMPILERS, LINUX_LINKER):
        private_program(component(prefix, "lib/llvm-21/bin/" + name), root / "bin" / name, runtime)
    for name in LINUX_ARCHIVE_TOOLS:
        private_program(Path("/usr/bin") / name, root / "bin" / name, runtime)
    resources = "lib/clang/21/include"
    copy_tree(component(prefix, "lib/llvm-21/" + resources), root / resources)

    # Use the native ABI for compilation even on machines with no development
    # packages. The files in this sysroot are for the compiler and linker only.
    sysroot = root / "sysroot"
    installed_files(
        ("libc6-dev", "linux-libc-dev", "libstdc++-15-dev"),
        Path("/usr/include"),
        sysroot / "usr/include",
    )
    gcc = Path("/usr/lib/gcc") / ARCH / "15"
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
        copy_file(gcc / name, sysroot / gcc.relative_to("/") / name)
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
        path = Path("/usr/lib") / ARCH / name
        copy_file(path, sysroot / path.relative_to("/"))
    copy_file(Path("/lib64/ld-linux-x86-64.so.2"), sysroot / "lib64/ld-linux-x86-64.so.2")


def install_python(args, runtime):
    root = runtime / "python"
    standard = root / "lib" / PYTHON
    copy_file(Path("/usr/bin") / PYTHON, root / "bin/python3")
    installed_files(
        ("libpython3.14-stdlib", "libpython3.14-minimal"), Path("/usr/lib") / PYTHON, standard
    )
    copy_tree(component(args.prefix, f"lib/{PYTHON}/tkinter"), standard / "tkinter")
    extension = f"lib/{PYTHON}/lib-dynload/_tkinter.cpython-314-{ARCH}.so"
    private_program(component(args.prefix, extension), root / extension, runtime)
    for library in ("tcl8.6", "tk8.6"):
        copy_tree(component(args.prefix, "share/tcltk/" + library), runtime / "tcltk" / library)

    site = root / "lib/python3/dist-packages"
    for name, release in PACKAGES.items():
        for part in (name, f"{name}-{release}.dist-info"):
            copy_tree(args.python_packages / part, site / part)
    backend = f"_cffi_backend.cpython-314-{ARCH}.so"
    copy_file(args.python_packages / backend, site / backend)
    # Check the isolated interpreter, including extension modules, without
    # depending on the builder's Python or shared library search path.
    probe = (
        "import tkinter, capstone, lz4.block, cryptography, cffi, pycparser;"
        "from cryptography.hazmat.primitives.ciphers import Cipher;"
        "import importlib.metadata as m; print(' '.join(m.version(n) for n in "
        + repr(tuple(PACKAGES))
        + "))"
    )
    actual = subprocess.check_output(
        [root / "bin/python3", "-I", "-B", "-c", probe],
        text=True,
        env={"PATH": "/usr/bin:/bin", "LANG": "C.UTF-8"},
        timeout=30,
    )
    if actual.strip() != " ".join(PACKAGES.values()):
        raise PreparationError("Bundled Python packages do not match the selected versions")


def build(args):
    if sys.platform != "linux" or platform.machine() != "x86_64":
        raise PreparationError("Build this package on x86-64 Linux")
    source = package_source(args)
    temporary = stage_source(args, source)
    try:
        runtime = temporary / "runtime"
        for name in PRIVATE_LIBRARIES:
            copy_file(component(args.prefix, f"lib/{ARCH}/{name}"), runtime / "lib" / name)
        for name in sorted(NOTICES):
            copy_file(
                component(args.prefix, f"share/doc/{name}/copyright"),
                temporary / "licenses" / (name + ".txt"),
            )
        copy_tree(Path("/usr/share/common-licenses"), temporary / "licenses/common-licenses")
        install_python(args, runtime)
        install_toolchain(args.prefix, runtime)
        private_program(Path("/usr/bin/cmake"), temporary / PATHS["cmake"], runtime)
        for name in ("Modules", "Templates"):
            copy_tree(Path("/usr/share/cmake-4.2") / name, runtime / "cmake/share/cmake-4.2" / name)
        copy_file(Path("/usr/bin/ninja"), temporary / PATHS["ninja"])
        copy_file(args.nstool, temporary / PATHS["nstool"])
        copy_file(args.launcher, temporary / LAUNCHER)
        copy_file(args.config_library, temporary / PATHS["settings"])
        bin_dir = Path(PATHS["toolchain"]) / "bin"
        compiler = bin_dir / LINUX_COMPILERS[0]
        sdk_identity = graphics_sdk(
            args.prefix, temporary / PATHS["graphics_sdk"], source, temporary / compiler
        )
        versions = dict(PACKAGES, nstool_source=NSTOOL_REVISION)
        for name, path in (
            ("python", PATHS["python"]),
            ("cmake", PATHS["cmake"]),
            ("ninja", PATHS["ninja"]),
            ("clang", compiler),
            ("lld", bin_dir / LINUX_LINKER),
        ):
            versions[name] = version([temporary / path, "--version"]).splitlines()[0]
        finish_bundle(args, source, temporary, versions, sdk_identity)
    finally:
        if temporary.exists():
            shutil.rmtree(temporary)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in (
        "python-packages",
        "nstool",
        "nstool-sources",
        "launcher",
        "config-library",
        "output",
    ):
        parser.add_argument("--" + name, type=lambda value: Path(value).resolve(), required=True)
    parser.add_argument(
        "--prefix",
        type=lambda value: Path(value).resolve(),
        default=Path("/usr"),
        help="optional additional /usr tree extracted from Ubuntu packages",
    )
    parser.add_argument(
        "--allow-dirty",
        action="store_true",
        help="create a development package from uncommitted inputs",
    )
    args = parser.parse_args()
    try:
        build(args)
    except (OSError, PreparationError, subprocess.SubprocessError) as error:
        parser.exit(1, f"Linux launcher package: {error}\n")


if __name__ == "__main__":
    main()
