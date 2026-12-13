"""Run an SDL test with isolated per-user settings."""

import os
from pathlib import Path
import subprocess
import sys
import tempfile


with tempfile.TemporaryDirectory(prefix="nabbit-sdl-") as temporary:
    environment = dict(os.environ, NABBIT_USER_DIR=str(Path(temporary) / "输入 配置"))
    subprocess.run([Path(sys.argv[1]).resolve()], env=environment, check=True, timeout=12)
