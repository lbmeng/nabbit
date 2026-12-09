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

        setting = user / "language.txt"
        run("load", "auto")
        for language in ("zh-Hans", "zh-Hant", "ja", "en-GB", "fr-CA", "auto"):
            run("save", language)
            assert setting.read_bytes() == (language + "\n").encode("ascii")
            run("load", language)
        setting.write_bytes(b"\xef\xbb\xbf zh-Hant\r\n")
        run("load", "zh-Hant")
        for content in (b"", b"not-a-language\n", b"pt-BR\n", b"fr\0junk", b"ja\n" + b" " * 100):
            setting.write_bytes(content)
            run("load", "auto")
        run("save", "fr")
        for language in ("pt-BR", "invalid", "../ja", "ja\nfr"):
            run("invalid", language)
            assert setting.read_bytes() == b"fr\n"
        run("locked", "ja")
        assert setting.read_bytes() == b"fr\n"
        assert list(user.iterdir()) == [setting], "failed writes left temporary files"

        if sys.platform == "linux":
            # Exercise long user roots without exceeding the limit per component
            for size in (1984, 2015):
                deep = root
                while size - len(os.fsencode(deep)) > 255:
                    deep /= "d" * 200
                deep /= "d" * (size - len(os.fsencode(deep)) - 1)
                deep.mkdir(parents=True)
                env["NABBIT_USER_DIR"] = str(deep)
                (deep / "language.txt").write_bytes(b"ja\n")
                run("load", "ja")

        env.pop("NABBIT_USER_DIR")
        env["LOCALAPPDATA"] = str(root / "local")
        default = root / "local/Nabbit"
        default.mkdir(parents=True)
        run("save", "de")
        assert (default / "language.txt").read_bytes() == b"de\n"
        run("load", "de")
    print("Language persistence, Unicode paths, invalid data and failed-write preservation passed")


if __name__ == "__main__":
    main()
