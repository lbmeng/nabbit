"""Check atomic shared settings, schema validation and independent writers."""

import os
from pathlib import Path
import subprocess
import sys
import tempfile


def main():
    executable = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(prefix="nabbit-settings-") as temporary:
        root = Path(temporary)
        user = root / "配置 空格" / "new"
        env = dict(os.environ, NABBIT_USER_DIR=str(user))

        def run(*args):
            subprocess.run([executable, *args], env=env, check=True, timeout=10)

        run("missing", "game.language", "1168")
        assert not user.exists(), "reading defaults created the user directory"
        run("set", "game.language", "zh-Hans")
        setting = user / "settings.ini"
        assert setting.read_bytes() == b"schema=1\ngame.language=zh-Hans\n"
        run("get", "game.language", "zh-Hans")
        run("directories", "", "")
        assert (user / "screenshots").is_dir()
        assert not (user.parent / "escape").exists()
        run("default", "game.language", "ja")
        run("get", "game.language", "zh-Hans")
        run("default", "window.fullscreen", "0")
        run("get", "window.fullscreen", "0")
        run("small", "game.language", "")
        run("set", "future.option", "retained=value#semicolon;")
        run("set", "audio.device", "")
        run("set", "game.language", "en-US")
        run("get", "future.option", "retained=value#semicolon;")
        run("get", "audio.device", "")
        run("batch", "", "")
        before = setting.read_bytes()
        for key, value in (
            ("../outside", "x"),
            ("schema", "2"),
            ("game.language", "ja\nfr"),
            ("bad key", "value"),
            ("game.language", " value"),
            ("game.language", "x" * 1024),
            ("a" * 64, "x"),
        ):
            run("reject", key, value, "87")
            assert setting.read_bytes() == before
        run("locked", "game.language", "ja")
        assert setting.read_bytes() == before
        assert not list(user.glob("*.tmp")), "failed replacement left a temporary file"

        setting.write_bytes(b"\xef\xbb\xbf# Comment\r\n schema = 1 \r\n game.language = ja\r\n")
        run("get", "game.language", "ja")
        setting.write_bytes("schema=1\nfuture.label=中文目录\n".encode("utf-8"))
        run("set", "game.language", "fr")
        assert "future.label=中文目录\n" in setting.read_text(encoding="utf-8")
        invalid = (
            b"",
            b"schema=2\n",
            b"schema=1\nschema=1\n",
            b"schema=1\nno-equals\n",
            b"schema=1\nx=a\0b\n",
            b"schema=1\nx=\xff\n",
            b"x=value\n",
            b"schema=1\nx=" + b"a" * 1024 + b"\n",
            b" " * 65537,
        )
        for content in invalid:
            setting.write_bytes(content)
            run("reject", "game.language", "ja")
            assert setting.read_bytes() == content, "an invalid document was overwritten"
        setting.write_bytes(b"schema=2\n")
        run("missing", "game.language", "1306")
        setting.write_bytes(b"schema=1\n")
        workers = [
            subprocess.Popen([executable, "many", f"worker.{i}", ""], env=env) for i in range(8)
        ]
        try:
            for worker in workers:
                assert worker.wait(timeout=15) == 0
        finally:
            for worker in workers:
                if worker.poll() is None:
                    worker.kill()
                    worker.wait()
        for i in range(8):
            run("get", f"worker.{i}", "23")
        assert not list(user.glob("*.tmp"))
        env.pop("NABBIT_USER_DIR")
        env["LOCALAPPDATA"] = str(root / "default")
        run("set", "game.language", "de")
        assert "Nabbit" in {path.name for path in (root / "default").iterdir()}
        assert (root / "default/Nabbit/settings.ini").is_file()
        run("get", "game.language", "de")
    print("Shared settings, concurrent updates, Unicode paths and failed-write preservation passed")


if __name__ == "__main__":
    main()
