"""Keep option validation and future-schema checks outside the player's profile."""

import os
from pathlib import Path
import subprocess
import sys
import tempfile


with tempfile.TemporaryDirectory(prefix="nabbit-options-") as temporary:
    user = Path(temporary) / "选项 设置"
    environment = dict(os.environ, NABBIT_USER_DIR=str(user))
    executable = Path(sys.argv[1]).resolve()
    subprocess.run([executable], env=environment, check=True, timeout=10)
    settings = user / "settings.ini"
    settings.write_bytes(b"schema=2\n")
    subprocess.run([executable, "future"], env=environment, check=True, timeout=10)
    assert settings.read_bytes() == b"schema=2\n"
