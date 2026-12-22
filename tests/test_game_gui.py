import mmap
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from nabbit_tools.icon import icon_png
from nabbit_tools.identity import application_id, release_profile


def main():
    executable = Path(sys.argv[1]).resolve()
    with executable.open("rb") as stream:
        source = Path(__file__).resolve().parents[1]
        icon = source / "src/common/assets/nabbit.ico"
        app_id = application_id(release_profile(source))
        with mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as binary:
            assert binary.find(icon_png(icon)) >= 0, "missing embedded game icon"
            assert binary.find(app_id.encode() + b"\0") >= 0, "missing game application ID"
        if os.name != "nt":
            assert stream.read(5) == b"\x7fELF\x02", "expected 64-bit ELF"
        else:
            import ctypes

            assert ctypes.windll.shell32.ExtractIconExW(str(executable), -1, None, None, 0) == 1
            assert stream.read(2) == b"MZ"
            stream.seek(0x3C)
            pe_offset = struct.unpack("<I", stream.read(4))[0]
            stream.seek(pe_offset)
            assert stream.read(4) == b"PE\0\0"
            # Subsystem is at offset 68 in both PE32 and PE32+ optional headers
            stream.seek(pe_offset + 4 + 20 + 68)
            assert struct.unpack("<H", stream.read(2))[0] == 2, "expected Windows GUI subsystem"
    with tempfile.TemporaryDirectory(prefix="nabbit-gui-", dir=executable.parent) as temporary:
        root = Path(temporary)
        user = root / "user"
        env = dict(os.environ, NABBIT_USER_DIR=str(user))
        subprocess.run(
            [executable, "--help"],
            cwd=root,
            env=env,
            close_fds=True,
            creationflags=getattr(subprocess, "DETACHED_PROCESS", 0),
            check=True,
            timeout=10,
        )
        log = user / "logs/nabbit.log"
        content = log.read_text(encoding="utf-8")
        assert "nabbit-game [generated-image-directory]" in content
        assert "[log] Nabbit started " in content

        # Quoted arguments and early fatal diagnostics must survive the GUI entry point
        missing_images = root / "missing images"
        result = subprocess.run(
            [executable, missing_images], cwd=root, env=env, capture_output=True, timeout=10
        )
        assert result.returncode == 1, result.returncode
        assert result.stdout == result.stderr == b""
        content = log.read_text(encoding="utf-8")
        assert "cannot open a generated module image" in content
        assert "Recent function entries:" in content
        assert "nabbit-game [generated-image-directory]" in (log.parent / "nabbit.log.1").read_text(
            encoding="utf-8"
        )

        # Opening an empty module distinguishes Unicode handling from a missing path
        unicode_images = root / "游戏 images"
        unicode_images.mkdir()
        (unicode_images / "main.bin").write_bytes(b"")
        result = subprocess.run(
            [executable, unicode_images], cwd=root, env=env, capture_output=True, timeout=10
        )
        assert result.returncode == 1
        assert "generated image size mismatch" in log.read_text(encoding="utf-8")

        invalid_catalog = root / "着色器 清单.bin"
        invalid_catalog.write_bytes(b"invalid catalog")
        result = subprocess.run(
            [executable, "--prepare-graphics", invalid_catalog, root / "准备 结果.json"],
            cwd=root,
            env=env,
            capture_output=True,
            timeout=10,
        )
        assert result.returncode == 1
        assert "invalid or oversized shader catalog" in log.read_text(encoding="utf-8")
        assert not (root / "cache").exists()
        # An unattended graphics worker must return errors without a modal dialog
        blocked_user = root / "blocked-user"
        blocked_user.write_bytes(b"not a directory")
        result = subprocess.run(
            [executable, "--prepare-graphics", invalid_catalog, root / "failed.json"],
            cwd=root,
            env=dict(env, NABBIT_USER_DIR=str(blocked_user)),
            capture_output=True,
            timeout=5,
        )
        assert result.returncode == 1
        assert b"Cannot create the log directory" in result.stderr
    print("Native executable, detached startup, argument parsing and early diagnostics passed")


if __name__ == "__main__":
    main()
