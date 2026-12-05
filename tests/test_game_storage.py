"""Run the Windows storage checks with original minimal storage images."""

from pathlib import Path
import struct
import subprocess
import sys
import tempfile

with tempfile.TemporaryDirectory(prefix="nabbit-storage-") as directory:
    root = Path(directory)
    (root / "system").mkdir()
    header = struct.pack("<10Q", 0x50, 80, 0, 80, 0, 80, 0, 80, 0, 80)
    (root / "romfs.bin").write_bytes(header + b"G")
    (root / "system/0100000000000802.bin").write_bytes(header + b"S")
    subprocess.run([sys.argv[1], directory], check=True, timeout=10)
    (root / "system/0100000000000802.bin").write_bytes(b"bad image")
    result = subprocess.run([sys.argv[1], directory], timeout=10)
    if result.returncode != 2:
        raise SystemExit("invalid storage image was not rejected")
