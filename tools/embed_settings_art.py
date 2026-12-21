"""Pack the user-supplied settings banner and controller photos into a C++ include."""

import argparse
import base64
from pathlib import Path


def emit(stream, name, data):
    stream.write(f"static constexpr char {name}[] =\n")
    for i in range(0, len(data), 32):
        stream.write('    "' + "".join(f"\\x{b:02x}" for b in data[i : i + 32]) + '"\n')
    stream.write('    "";\n')


def main():
    root = Path(__file__).resolve().parents[1]
    default_banner = root / "src/game/graphics/assets/game_settings_bg.png"
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("banner", type=Path, nargs="?", default=default_banner)
    args = parser.parse_args()
    with args.output.open("w", encoding="ascii", newline="\n") as stream:
        emit(stream, "game_settings_bg", args.banner.read_bytes() if args.banner.is_file() else b"")
        for model in ("360", "one"):
            photo = root / "third_party/controllers" / f"xbox-{model}.png.b64"
            emit(
                stream,
                "xbox_" + model,
                base64.b64decode(b"".join(photo.read_bytes().split()), validate=True),
            )


if __name__ == "__main__":
    main()
