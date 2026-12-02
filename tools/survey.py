"""Inspect user-supplied decrypted NSO files without copying their contents."""

import argparse
import json
import sys
from pathlib import Path

from nabbit_tools.elf32 import inspect_aarch32
from nabbit_tools.nso import FormatError, inspect_npdm, parse_nso


def bounded_read(path: Path, limit: int) -> bytes:
    with path.open("rb") as file:
        data = file.read(limit + 1)
    if len(data) > limit:
        raise FormatError(f"input exceeds {limit} bytes: {path.name}")
    return data


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("modules", nargs="+", type=Path)
    parser.add_argument("--npdm", type=Path)
    parser.add_argument("--output", type=Path)
    parser.add_argument(
        "--dynamic", action="store_true", help="inspect MOD0/ELF32; requires an AArch32 NPDM"
    )
    args = parser.parse_args()
    try:
        report = {"schema_version": 1, "game_support": "unverified", "modules": []}
        if args.npdm:
            report["process"] = inspect_npdm(bounded_read(args.npdm, 1024 * 1024))
        if args.dynamic and report.get("process", {}).get("architecture") != "aarch32":
            raise FormatError("dynamic inspection requires an explicit AArch32 NPDM")
        for path in args.modules:
            try:
                nso = parse_nso(bounded_read(path, 256 * 1024 * 1024))
                module = {"file": path.name, **nso.report()}
                if args.dynamic:
                    module["dynamic"] = inspect_aarch32(nso)
                report["modules"].append(module)
            except FormatError as error:
                raise FormatError(f"{path.name}: {error}") from error
        encoded = json.dumps(report, ensure_ascii=False, indent=2) + "\n"
        if args.output:
            args.output.write_text(encoded, encoding="utf-8", newline="\n")
        else:
            sys.stdout.write(encoded)
        return 0
    except (OSError, FormatError) as error:
        print(f"survey: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
