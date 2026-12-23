"""Run the native storage code without exposing a maintenance CLI to players."""

import json
from pathlib import Path
import subprocess
import sys

DRIVER = Path(sys.argv.pop(1)).resolve()
TITLE = "0100ea80032ea000"
DEFAULT_PROFILE = "4e534d42554450430100000000000001"


def invoke(action, user, **fields):
    data = json.dumps(dict(fields, action=action, user=str(user)), ensure_ascii=False)
    result = subprocess.run([DRIVER], input=data.encode(), capture_output=True, timeout=15)
    if result.returncode:
        if result.returncode != 1:
            raise AssertionError((result.returncode, result.stderr))
        raise ValueError(result.stderr.decode("utf-8", "replace"))
    return json.loads(result.stdout)


class Saves:
    def __init__(self, user, profile):
        self.user, self.profile = user, profile
        self.root = user / "save" / TITLE / profile
        self.backups = user / "backups" / TITLE / profile

    def export(self, path):
        return Path(invoke("export", self.user, profile=self.profile, path=str(path)))

    def backup(self):
        return Path(invoke("backup", self.user, profile=self.profile))

    def restore(self, path, interrupt=False):
        return invoke(
            "restore", self.user, profile=self.profile, path=str(path), interrupt=interrupt
        )

    def prune(self, keep=5):
        return invoke("prune", self.user, profile=self.profile, keep=keep)
