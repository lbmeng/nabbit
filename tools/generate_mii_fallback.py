"""Build original, invisible Mii geometry; no firmware, keys or game inputs.

The file layout is documented by nxnative's MiiModel investigation:
https://git.dukantic.fr/dukantic/nxnative_patch/src/commit/1d4b8e82bcbae79fe10164d210779a4060b61605/dm/host/hle_mii.c
This generator implements that format independently. It supplies no Nintendo
models/textures. Every slot shares a blank tile and each mesh has zero area.
"""

import argparse
from pathlib import Path
import struct
import sys
import tempfile
import zlib

if __name__ == "__main__":
    sys.path.insert(0, str(Path(__file__).resolve().parent))

from pack_romfs import align, pack


TEXTURE_COUNTS = (132, 62, 24, 2, 12, 12, 20, 2, 37, 6, 18)
SHAPE_COUNTS = (4, 12, 12, 132, 132, 132, 132, 132, 132, 1, 18, 18)


def resource_files():
    # The default character loader registers even the textures it never
    # draws. A missing entry leaves a null NVN object for the flags query.
    tile_offset = 0x64 + sum(TEXTURE_COUNTS) * 0x1C
    tile = bytes(512)  # one aligned block, shared by all 8x8, single-level images
    packed = zlib.compress(tile, level=0)
    texture = bytearray(tile_offset + len(packed))
    struct.pack_into("<4s2I", texture, 0, b"NXTR", 1, len(texture))
    struct.pack_into("<22I", texture, 12, *([4096] * 22))
    for offset in range(0x64, tile_offset, 0x1C):
        # Data bounds, storage flags, alignment, dimensions, format, mip levels.
        struct.pack_into(
            "<5I2H2B", texture, offset, tile_offset, len(tile), len(packed), 0x806, 512, 8, 8, 3, 1
        )
    texture[tile_offset:] = packed

    # Tables are followed by hair/faceline transforms and an aligned mesh.
    mesh_offset = align(0x6C + sum(SHAPE_COUNTS) * 0x58 + 132 * 0x48 + 12 * 0x24, 16)
    mesh = bytes(32)  # one origin vertex; uint16 indices (0, 0, 0) at +16
    compressed = zlib.compress(mesh, level=0)
    shape = bytearray(mesh_offset + len(compressed))
    struct.pack_into("<24I", shape, 12, *([4096] * 24))
    for index in range(sum(SHAPE_COUNTS)):
        entry = 0x6C + index * 0x58
        struct.pack_into("<3I", shape, entry, mesh_offset, len(mesh), len(compressed))
        struct.pack_into("<I", shape, entry + 0x24, 8)  # position attribute size
        struct.pack_into("<2I", shape, entry + 0x38, 16, 6)  # indices
    shape[mesh_offset:] = compressed
    return {
        **{
            f"NXTexture{quality}{gamma}.dat": bytes(texture)
            for quality in ("Low", "Mid")
            for gamma in ("Linear", "SRGB")
        },
        **{f"Shape{quality}.dat": bytes(shape) for quality in ("Mid", "High")},
    }


def generate(output, header=None):
    with tempfile.TemporaryDirectory(prefix="nabbit-mii-") as temporary:
        source = Path(temporary)
        for name, data in resource_files().items():
            (source / name).write_bytes(data)
        pack(source, output)
    if header:
        data = output.read_bytes()
        lines = [
            "/* Original synthetic Mii fallback. Generated; do not edit. */",
            "static const unsigned char nabbit_mii_fallback[] = {",
        ]
        lines.extend(
            "    " + ",".join(f"0x{byte:02x}" for byte in data[start : start + 24]) + ","
            for start in range(0, len(data), 24)
        )
        lines.append("};\n")
        header.parent.mkdir(parents=True, exist_ok=True)
        header.write_text("\n".join(lines), encoding="ascii", newline="\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--header", type=Path)
    args = parser.parse_args()
    generate(args.output, args.header)
