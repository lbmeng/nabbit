"""Check prebuilt graphics inputs before CMake imports their targets."""

import argparse
from pathlib import Path
import sys

if __name__ == "__main__":
    sys.path.insert(0, str(Path(__file__).resolve().parent))

from nabbit_tools.graphics_sdk import ABI, HOST, verify_sdk
from nabbit_tools.process import PreparationError


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--target", choices=ABI, default=HOST)
    args = parser.parse_args()
    try:
        print(
            verify_sdk(
                args.directory,
                Path(__file__).resolve().parents[1],
                args.compiler,
                target=args.target,
            )
        )
    except (OSError, PreparationError, ValueError) as error:
        parser.exit(1, f"Graphics SDK: {error}\n")


if __name__ == "__main__":
    main()
