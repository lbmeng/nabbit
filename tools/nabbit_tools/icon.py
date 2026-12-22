"""Read the full-size PNG from the shared Windows icon."""

from pathlib import Path
import struct
import sys


def icon_png(path):
    data = path.read_bytes()
    if len(data) < 6:
        raise ValueError("Truncated ICO header")
    reserved, kind, count = struct.unpack_from("<HHH", data)
    if reserved or kind != 1:
        raise ValueError("Expected an ICO file")
    directory = data[6 : 6 + count * 16]
    if len(directory) != count * 16:
        raise ValueError("Truncated ICO directory")
    for width, height, size, offset in struct.iter_unpack("<BB6xII", directory):
        # ICO encodes a 256 pixel dimension as zero
        if width == height == 0:
            image = data[offset : offset + size]
            if len(image) == size and image.startswith(b"\x89PNG\r\n\x1a\n"):
                return image
    raise ValueError("The application icon needs a 256x256 PNG entry")


def embed_icon(icon, output):
    png = icon_png(icon)
    with output.open("w", encoding="ascii", newline="\n") as stream:
        stream.write('#include "application_icon.h"\n\nconst unsigned char nabbit_icon_png[] = {\n')
        for start in range(0, len(png), 16):
            stream.write("    " + ", ".join(f"0x{b:02x}" for b in png[start : start + 16]) + ",\n")
        stream.write("};\nconst size_t nabbit_icon_size = sizeof nabbit_icon_png;\n")


if __name__ == "__main__":
    embed_icon(Path(sys.argv[1]), Path(sys.argv[2]))
