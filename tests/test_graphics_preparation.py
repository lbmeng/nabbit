"""Run cold and warm Vulkan preparation with an explicitly supplied local catalog."""

import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile


def main():
    game, catalog = (Path(arg).resolve(strict=True) for arg in sys.argv[1:])
    with tempfile.TemporaryDirectory(prefix="nabbit-prepare-") as tmp:
        root = Path(tmp)
        user = root / "玩家"
        report = root / "result.json"
        for run in range(2):
            report.unlink(missing_ok=True)
            subprocess.run(
                [game, "--prepare-graphics", catalog, report],
                cwd=root,
                env=dict(os.environ, NABBIT_USER_DIR=str(user)),
                timeout=1800,
                check=True,
            )
            result = json.loads(report.read_text(encoding="utf-8"))
            log = (user / "logs/nabbit.log").read_text(encoding="utf-8")
            assert result["status"] == "complete" and result["cache_saved"], result
            assert result["ready"] == result["programs"] > 0, result
            assert "could not publish the pipeline cache" not in log, log[-1000:]
            assert (result["pipeline_cache_loaded_bytes"] > 0) == bool(run), result
            print(
                f"Prepared {result['programs']} programs with {result['pipeline_cache_loaded_bytes']} cached bytes"
            )


if __name__ == "__main__":
    main()
