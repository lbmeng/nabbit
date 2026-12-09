"""Expose the imported game's supported NACP language bits to the host."""

import argparse
from pathlib import Path
import struct


def language_mask(data):
    if len(data) != 0x4000:
        raise ValueError("expected a 0x4000-byte control.nacp")
    mask = struct.unpack_from("<I", data, 0x302C)[0]
    if not mask or mask & ~0xFFFF:
        raise ValueError("unsupported or empty NACP language mask")
    return mask


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("control", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    mask = language_mask(args.control.read_bytes())
    header = f"#pragma once\n#define GAME_LANGUAGE_MASK 0x{mask:04x}u\n".encode("ascii")
    if not args.output.exists() or args.output.read_bytes() != header:
        args.output.write_bytes(header)


if __name__ == "__main__":
    main()
