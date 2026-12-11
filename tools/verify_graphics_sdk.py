"""Check prebuilt graphics inputs before CMake imports their targets."""

import argparse
from pathlib import Path

from nabbit_tools.graphics_sdk import verify_sdk
from nabbit_tools.process import PreparationError


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--compiler", type=Path, required=True)
    args = parser.parse_args()
    try:
        print(verify_sdk(args.directory, Path(__file__).resolve().parents[1], args.compiler))
    except (OSError, PreparationError, ValueError) as error:
        parser.exit(1, f"Graphics SDK: {error}\n")


if __name__ == "__main__":
    main()
