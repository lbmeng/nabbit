"""Exercise the ELF entry point independently of Tk and game resources."""

import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from nabbit_tools.icon import icon_png


BINARY = Path(sys.argv.pop(1)).resolve()


class BootstrapTests(unittest.TestCase):
    def test_embedded_icon_works_without_the_package(self):
        icon = Path(__file__).resolve().parents[1] / "src/common/assets/nabbit.ico"
        with tempfile.TemporaryDirectory() as temporary:
            binary = Path(temporary) / "NabbitLauncher"
            shutil.copy2(BINARY, binary)
            data = subprocess.check_output([binary, "--print-icon"], cwd=temporary, timeout=5)
            self.assertEqual(data, icon_png(icon))

    def test_relocated_package_uses_private_python_and_tk(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary).resolve()
            package = root / "启动器 with spaces"
            python = package / "runtime/python/bin/python3"
            python.parent.mkdir(parents=True)
            shutil.copy2(BINARY, package / "NabbitLauncher")
            shortcut = root / "shortcut"
            shortcut.symlink_to(package / "NabbitLauncher")
            for lang, expected in (("C", "bundled Python"), ("zh_TW.UTF-8", "随附的 Python")):
                env = dict(os.environ, LC_ALL="", LC_MESSAGES=lang, LANG="en_US.UTF-8")
                missing = subprocess.run([shortcut], cwd=root, env=env, capture_output=True)
                self.assertNotEqual(missing.returncode, 0)
                self.assertIn(expected.encode(), missing.stderr)
            python.write_text(
                '#!/bin/sh\nprintf "%s\\n" "$PWD" "$TCL_LIBRARY" "$TK_LIBRARY" "$@"\nexit 23\n'
            )
            python.chmod(0o755)
            result = subprocess.run(
                [shortcut],
                cwd=root,
                capture_output=True,
                encoding="utf-8",
                env=dict(os.environ, TCL_LIBRARY="ignored", TK_LIBRARY="ignored"),
            )
            self.assertEqual(result.returncode, 23)
            self.assertEqual(
                result.stdout.splitlines(),
                [
                    str(package),
                    str(package / "runtime/tcltk/tcl8.6"),
                    str(package / "runtime/tcltk/tk8.6"),
                    "-I",
                    "-B",
                    "source/tools/launcher.py",
                ],
            )


if __name__ == "__main__":
    unittest.main()
