"""Check both command lines for the settings artwork generator."""

from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile


def main():
    script = Path(__file__).resolve().parents[1] / "tools/embed_settings_art.py"
    banner = Path(sys.argv[1]).resolve()
    if banner.is_file():
        header = banner.read_bytes()[:24]
        assert header[:8] == b"\x89PNG\r\n\x1a\n"
        assert struct.unpack_from(">II", header, 16) == (1280, 140)
    with tempfile.TemporaryDirectory(prefix="nabbit-art-") as directory:
        output = Path(directory) / "settings.inc"

        def generate(*args):
            subprocess.run([sys.executable, "-B", script, output, *args], cwd=directory, check=True)
            return output.read_bytes()

        default = generate()
        assert default == generate(banner)
        data = re.findall(rb"\\x([0-9a-f]{2})", default.split(b";", 1)[0])
        assert bytes.fromhex(b"".join(data).decode()) == (
            banner.read_bytes() if banner.is_file() else b""
        )
        custom = Path(directory) / "custom banner.png"
        custom.write_bytes(b"\x00\xff")
        assert generate(custom).startswith(
            b'static constexpr char game_settings_bg[] =\n    "\\x00\\xff"\n'
        )
        custom.unlink()
        assert generate(custom).startswith(b'static constexpr char game_settings_bg[] =\n    "";\n')


if __name__ == "__main__":
    main()
