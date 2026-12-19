"""Assemble native Linux build inputs from an Ubuntu amd64 build host."""

from pathlib import Path
import shutil

from .graphics_sdk import LINUX_LIBRARIES, write_manifest
from .process import PreparationError


ARCH = "x86_64-linux-gnu"


def component(prefix, name):
    """Allow a separately staged /usr tree for packages missing from the host."""
    for root in (prefix, Path("/usr")):
        path = root / name
        if path.exists():
            return path
    raise PreparationError(f"Missing Linux package input: {name}")


def copy_file(source, target):
    target.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(source, target)


def graphics_sdk(prefix, destination, source, compiler):
    # Copy only the headers and link inputs consumed by the Linux runtime
    for name in (
        "SDL3",
        "shaderc",
        "vulkan",
        "vk_video",
        "pango-1.0",
        "cairo",
        "harfbuzz",
        "glib-2.0",
        "openssl",
    ):
        shutil.copytree(
            component(prefix, "include/" + name),
            destination / "include" / name,
            ignore=shutil.ignore_patterns("*.hpp"),
        )
    for name in ("configuration.h", "opensslconf.h"):
        copy_file(
            component(prefix, f"include/{ARCH}/openssl/{name}"),
            destination / "include/openssl" / name,
        )
    copy_file(
        component(prefix, f"lib/{ARCH}/glib-2.0/include/glibconfig.h"),
        destination / "include/glib-2.0/glibconfig.h",
    )
    for name in LINUX_LIBRARIES:
        copy_file(component(prefix, f"lib/{ARCH}/{name}"), destination / "lib" / name)
    for name, package in (
        ("SDL3", "libsdl3-0"),
        ("shaderc", "libshaderc1"),
        ("Vulkan", "libvulkan-dev"),
        ("GLib", "libglib2.0-dev"),
        ("Cairo", "libcairo2-dev"),
        ("Pango", "libpango1.0-dev"),
        ("HarfBuzz", "libharfbuzz-dev"),
        ("OpenSSL", "libssl3t64"),
    ):
        copy_file(
            component(prefix, f"share/doc/{package}/copyright"),
            destination / "licenses" / (name + ".txt"),
        )
    return write_manifest(destination, source, compiler, target="Linux")
