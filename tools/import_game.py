"""Import XCI/NSP content through NSTool; importing does not enable game execution."""

import argparse
import math
from pathlib import Path
import sys

if __name__ == "__main__":
    sys.path.insert(0, str(Path(__file__).resolve().parent))

from nabbit_tools.content_meta import NABBIT_TITLE_ID
from nabbit_tools.importer import ImportOptions, import_game
from nabbit_tools.package import ImportFailure


def title_id(value):
    if len(value) != 16 or any(c not in "0123456789abcdefABCDEF" for c in value):
        raise argparse.ArgumentTypeError("title ID must contain exactly 16 hexadecimal digits")
    return int(value, 16)


def timeout(value):
    try:
        result = float(value)
    except ValueError as error:
        raise argparse.ArgumentTypeError("timeout must be a positive number") from error
    if not math.isfinite(result) or result <= 0:
        raise argparse.ArgumentTypeError("timeout must be a finite positive number")
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="base .nsp or .xci")
    parser.add_argument("--update", type=Path, help="optional matching update .nsp or .xci")
    parser.add_argument(
        "--out", type=Path, required=True, help="new output directory; never overwritten"
    )
    parser.add_argument("--keys", type=Path, required=True, help="user-provided prod.keys")
    parser.add_argument("--nstool", type=Path, required=True, help="NSTool 1.9.2 executable")
    parser.add_argument(
        "--ticket", type=Path, action="append", default=[], help="additional ordinary ticket file"
    )
    parser.add_argument(
        "--work-dir", type=Path, help="new scratch directory; default is created under TMPDIR"
    )
    parser.add_argument("--title-id", type=title_id, default=NABBIT_TITLE_ID)
    parser.add_argument("--timeout", type=timeout, default=600, help="seconds per NSTool call")
    args = parser.parse_args()
    try:
        options = ImportOptions(
            args.source,
            args.out,
            args.keys,
            args.nstool,
            args.update,
            args.work_dir,
            args.title_id,
            args.timeout,
            tuple(args.ticket),
        )
        manifest = import_game(
            options, progress=lambda text: print(text, file=sys.stderr, flush=True)
        )
        print(
            f"Imported {manifest['title_id']} version {manifest['effective_version']} to {args.out}"
        )
        print("Game execution remains unverified; this command only imports files")
        return 0
    except (OSError, ImportFailure) as error:
        print(f"import: {error}", file=sys.stderr)
        print(
            "Scratch data is retained; an output with .import-incomplete must not be used",
            file=sys.stderr,
        )
        return 1
    except KeyboardInterrupt:
        print("import: cancelled; scratch and incomplete output are retained", file=sys.stderr)
        return 130


if __name__ == "__main__":
    raise SystemExit(main())
