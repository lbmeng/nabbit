"""Run the SDL settings fixture without touching the player's settings."""

import os
from pathlib import Path
import subprocess
import sys
import tempfile


with tempfile.TemporaryDirectory(prefix="nabbit-settings-ui-") as directory:
    env = dict(os.environ, NABBIT_USER_DIR=directory)
    command = [Path(arg).resolve() for arg in sys.argv[1:]]
    result = subprocess.run(command, cwd=directory, env=env, timeout=25)
    if (Path(directory) / "imgui.ini").exists():
        raise RuntimeError("The settings panel leaked window state to imgui.ini")
    raise SystemExit(result.returncode)
