"""Exercise language preference persistence in isolated user directories."""

import os
from pathlib import Path
import subprocess
import sys
import tempfile


def main():
    executable = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(prefix="nabbit-language-") as temporary:
        root = Path(temporary)
        user = root / "语言 空格"
        user.mkdir()
        env = dict(os.environ, NABBIT_USER_DIR=str(user))

        def run(mode, value):
            subprocess.run([executable, mode, value], env=env, check=True, timeout=10)

        setting = user / "settings.ini"
        legacy = user / "language.txt"
        run("load", "auto")
        for language in ("zh-Hans", "zh-Hant", "ja", "en-GB", "fr-CA", "auto"):
            run("save", language)
            assert setting.read_bytes() == ("schema=1\ngame.language=" + language + "\n").encode(
                "ascii"
            )
            run("load", language)
        setting.unlink()
        legacy.write_bytes(b"\xef\xbb\xbf zh-Hant\r\n")
        run("load", "zh-Hant")
        assert setting.read_bytes() == b"schema=1\ngame.language=zh-Hant\n"
        assert legacy.read_bytes() == b"\xef\xbb\xbf zh-Hant\r\n"
        legacy.write_bytes(b"fr\n")
        run("load", "zh-Hant")
        for content in (b"", b"not-a-language\n", b"pt-BR\n", b"fr\0junk", b"ja\n" + b" " * 100):
            setting.unlink(missing_ok=True)
            legacy.write_bytes(content)
            run("load", "auto")
            assert not setting.exists(), "invalid legacy data was migrated"
        for content in (b"schema=1\ngame.language=pt-BR\n", b"schema=2\n", b"invalid\n"):
            legacy.write_bytes(b"fr\n")
            setting.write_bytes(content)
            run("load", "auto")
            assert setting.read_bytes() == content
        setting.write_bytes(b"schema=1\nfuture.option=preserved\n")
        run("save", "fr")
        expected = b"schema=1\nfuture.option=preserved\ngame.language=fr\n"
        for language in ("pt-BR", "invalid", "../ja", "ja\nfr"):
            run("invalid", language)
            assert setting.read_bytes() == expected
        run("locked", "ja")
        assert setting.read_bytes() == expected
        assert not list(user.glob("*.tmp")), "failed writes left temporary files"

        # Use extended Windows paths independently of the runner's long path policy
        base = root.resolve()
        if os.name == "nt":
            base = Path("\\\\?\\" + str(base))

        def units(path):
            if os.name == "nt":
                return len(str(path).encode("utf-16-le")) // 2
            return len(os.fsencode(path))

        with tempfile.TemporaryDirectory(dir=base) as directory:
            for size in (1984, 2015):
                deep = Path(directory)
                while size - units(deep) > 255:
                    deep /= "d" * 200
                deep /= "d" * (size - units(deep) - 1)
                deep.mkdir(parents=True)
                env["NABBIT_USER_DIR"] = str(deep)
                (deep / "language.txt").write_bytes(b"ja\n")
                run("load", "ja")
                assert (deep / "settings.ini").read_bytes() == b"schema=1\ngame.language=ja\n"

        env.pop("NABBIT_USER_DIR")
        env["LOCALAPPDATA" if os.name == "nt" else "XDG_DATA_HOME"] = str(root / "local")
        default = root / "local/Nabbit"
        default.mkdir(parents=True)
        run("save", "de")
        assert (default / "settings.ini").read_bytes() == b"schema=1\ngame.language=de\n"
        run("load", "de")
    print("Language migration, persistence, Unicode paths and failed-write preservation passed")


if __name__ == "__main__":
    main()
