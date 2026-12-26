"""Collect local NVN shader programs for graphics preparation."""

import argparse
import json
from pathlib import Path
import sys
import time

if __name__ == "__main__":
    sys.path.insert(0, str(Path(__file__).resolve().parent))

from nabbit_tools.nso import FormatError
from nabbit_tools.archive import use_yaz0_library
from nabbit_tools.preparation import atomic_json, file_digest
from nabbit_tools.shader_catalog import Catalog, write_catalog


def collect(game, output, progress=lambda **event: None, check=lambda: None):
    output = Path(output).resolve()
    if output.is_relative_to(Path(game).resolve()):
        raise FormatError("write the shader catalog outside the imported game")
    catalog = Catalog(check)
    catalog.scan_game(game, progress, output.parent / "shader-resources")
    write_catalog(output, catalog)
    report = catalog.report()
    report["binary_sha256"] = file_digest(output, check)
    atomic_json(output.with_suffix(".json"), report)
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--decoder", type=Path, help="optional native Yaz0 decoder library")
    args = parser.parse_args()
    previous = 0

    def progress(**event):
        nonlocal previous
        now = time.monotonic()
        if now - previous > 0.25 or event["completed"] == event["total"]:
            print(json.dumps({"protocol": 1, "type": "progress", **event}), flush=True)
            previous = now

    try:
        if args.decoder:
            use_yaz0_library(args.decoder)
        report = collect(args.game, args.output, progress)
        print(
            json.dumps(
                {
                    "protocol": 1,
                    "type": "complete",
                    "shaders": report["shaders"],
                    "programs": report["programs"],
                    "stages": report["stages"],
                }
            ),
            flush=True,
        )
    except (OSError, FormatError) as error:
        print(json.dumps({"protocol": 1, "type": "error", "message": str(error)}), flush=True)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
