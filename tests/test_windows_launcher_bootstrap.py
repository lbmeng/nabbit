"""Exercise the native Windows launcher without Tk or a game import."""

import ctypes
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from nabbit_tools.icon import icon_png


def check_windows_bootstrap(binary, python_home, home, environment=None):
    # Substitute a short-lived entry script in a separate copy to observe pythonw
    root = home / "启动器 with spaces"
    script = root / "source/tools/launcher.py"
    script.parent.mkdir(parents=True)
    launcher = root / "NabbitLauncher.exe"
    shutil.copy2(binary, launcher)
    assert ctypes.windll.shell32.ExtractIconExW(str(launcher), -1, None, None, 0) == 1
    icon = Path(__file__).resolve().parents[1] / "src/common/assets/nabbit.ico"
    assert icon_png(icon) in launcher.read_bytes()
    shutil.copytree(
        python_home,
        root / "runtime/python",
        ignore=shutil.ignore_patterns(
            "site-packages", "__pycache__", "test", "tests", "Doc", "Tools", "tcl"
        ),
    )
    script.write_text(
        "import sys\n"
        "from pathlib import Path\n"
        "root = Path(__file__).resolve().parents[2]\n"
        "assert Path.cwd() == root\n"
        "assert Path(sys.executable) == root / 'runtime/python/pythonw.exe'\n"
        "assert sys.flags.isolated and sys.dont_write_bytecode\n"
        "sys.exit(23)\n",
        encoding="utf-8",
    )
    result = subprocess.run([launcher], cwd=home, env=environment, timeout=30)
    assert result.returncode == 23, result.returncode


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="nabbit-bootstrap-") as temporary:
        check_windows_bootstrap(
            Path(sys.argv[1]).resolve(), Path(sys.base_prefix), Path(temporary).resolve()
        )
