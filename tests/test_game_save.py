import os
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from link_fixtures import linked_entry
from nabbit_tools.preparation import exclusive_lock


def main():
    executable = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(prefix="nabbit-save-", dir=executable.parent) as directory:
        for action in ("create", "verify", "rollback", "verify"):
            subprocess.run([executable, directory, action], check=True, timeout=10)
        current = Path(directory) / "save/0100ea80032ea000/4e534d42554450430100000000000001/current"
        generation = current.read_text(encoding="ascii")
        assert (current.parent / generation / "one.dat").read_bytes() == bytes.fromhex("78563412")
        original = current.read_bytes()
        other = "1234567890abcdef1234567890abcdef"
        first = "4e534d42554450430100000000000001"
        catalog = f"1:1:{first}/506c61796572,{other}/" + "第二位玩家".encode().hex()
        settings = Path(directory) / "settings.ini"
        settings.write_text("schema=1\nprofiles.catalog=" + catalog + "\n", encoding="utf-8")
        for action in ("create", "verify", "rollback", "verify"):
            subprocess.run([executable, directory, action], check=True, timeout=10)
        second = current.parent.parent / other / "current"
        assert second.is_file() and current.read_bytes() == original
        assert (second.parent / second.read_text() / "one.dat").read_bytes() == bytes.fromhex(
            "78563412"
        )
        settings.write_text(
            "schema=1\nprofiles.catalog=" + catalog.replace("1:1:", "1:0:", 1) + "\n",
            encoding="utf-8",
        )
        subprocess.run([executable, directory, "verify"], check=True, timeout=10)

        with exclusive_lock(current.parent / "lock", "save busy"):
            result = subprocess.run(
                [executable, directory, "verify"], capture_output=True, timeout=10
            )
            assert result.returncode != 0 and b"already in use" in result.stderr
            assert current.read_bytes() == original
        subprocess.run([executable, directory, "verify"], check=True, timeout=10)

        if os.name == "nt":
            target = current.parent / "target"
            target.mkdir()
        else:
            target = settings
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
