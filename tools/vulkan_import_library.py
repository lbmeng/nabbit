"""Create a MinGW import library from the installed Windows Vulkan loader."""

import argparse
from pathlib import Path
import re
import subprocess


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--loader", type=Path, required=True)
    parser.add_argument("--readobj", type=Path, required=True)
    parser.add_argument("--dlltool", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    exports = subprocess.check_output([args.readobj, "--coff-exports", args.loader], text=True)
    names = sorted(set(re.findall(r"^  Name: (vk[A-Za-z0-9_]+)$", exports, re.MULTILINE)))
    if "vkGetInstanceProcAddr" not in names or "vkCreateInstance" not in names:
        raise ValueError("the selected DLL does not export the Vulkan loader API")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    definition = args.output.with_suffix(".def")
    definition.write_text(
        "LIBRARY vulkan-1.dll\nEXPORTS\n" + "\n".join(names) + "\n", encoding="ascii"
    )
    subprocess.run(
        [args.dlltool, "-m", "i386:x86-64", "-d", definition, "-l", args.output], check=True
    )


if __name__ == "__main__":
    main()
