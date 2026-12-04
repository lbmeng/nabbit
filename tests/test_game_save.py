import subprocess
import sys
import tempfile
from pathlib import Path

from link_fixtures import linked_entry


def main():
    executable = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(prefix="nabbit-save-", dir=executable.parent) as directory:
        for action in ("create", "verify", "rollback", "verify"):
            subprocess.run([executable, directory, action], check=True, timeout=10)
        current = Path(directory) / "save/0100ea80032ea000/4e534d42554450430100000000000001/current"
        generation = current.read_text(encoding="ascii")
        assert (current.parent / generation / "one.dat").read_bytes() == bytes.fromhex("78563412")
        original = current.read_bytes()

        target = current.parent / "target"
        target.mkdir()
        with linked_entry(current.parent / generation / "outside", target):
            result = subprocess.run(
                [executable, directory, "verify"], capture_output=True, timeout=10
            )
            assert result.returncode != 0 and b"cannot load committed" in result.stderr
            assert current.read_bytes() == original
        subprocess.run([executable, directory, "verify"], check=True, timeout=10)

        assert len(original) == 20 and original.startswith(b"gen-")
        for malformed in (b"invalid save pointer", original[:-1], original + b"0"):
            current.write_bytes(malformed)
            result = subprocess.run(
                [executable, directory, "verify"], capture_output=True, timeout=10
            )
            assert result.returncode != 0 and b"invalid committed save pointer" in result.stderr
            assert current.read_bytes() == malformed
        current.write_bytes(b"gen-" + b"g" * 16)
        result = subprocess.run([executable, directory, "verify"], capture_output=True, timeout=10)
        assert result.returncode != 0 and b"invalid save generation" in result.stderr
    print("Save reload, uncommitted rollback and corrupt-pointer rejection passed")


if __name__ == "__main__":
    main()
