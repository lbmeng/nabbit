"""Require each ROM-free probe to pass and report its own results to CTest."""

import argparse
from xml.etree import ElementTree


PROBES = {
    "game-shader-gpu": (
        "GPU texture probe: ",
        "GPU storage probe verified ",
        "GPU readback verified gather order",
        "GPU readback verified TLDS selection of ",
        "GPU readback verified shared byte/half/word/vector exchange",
        "GPU readback verified 1D/2D raw loads",
        "GPU readback verified contended signed/unsigned image atomics",
        "GPU readback verified presentation FXAA",
    ),
    "game-settings-gpu": ("Settings pages, capture prompt, resizing and dismissal passed",),
    "game-linux-memory": ("Linux guest memory: PAGEMAP_SCAN ",),
    "game-windows-memory": ("Windows guest protections and GetWriteWatch passed",),
}


def verify(report, required):
    results = []
    for name in required:
        cases = [case for case in report.iter("testcase") if case.get("name") == name]
        if len(cases) != 1:
            raise ValueError(f"Expected one result for {name}, got {len(cases)}")
        (case,) = cases
        if case.get("status") != "run" or any(
            case.find(tag) is not None for tag in ("skipped", "failure", "error")
        ):
            raise ValueError(f"{name} did not pass")
        lines = (case.findtext("system-out") or "").splitlines()
        if any("skipped" in line.lower() for line in lines):
            raise ValueError(f"{name} skipped a probe")
        for marker in PROBES[name]:
            line = next((line for line in lines if line.startswith(marker)), None)
            if not line:
                raise ValueError(f"{name} did not report {marker}")
            results.append(line)
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("report", help="CTest --output-junit XML file")
    parser.add_argument("tests", nargs="+", choices=PROBES)
    args = parser.parse_args()
    try:
        for line in verify(ElementTree.parse(args.report), args.tests):
            print(line)
    except (OSError, ValueError, ElementTree.ParseError) as error:
        parser.exit(1, f"Required probe failed: {error}\n")


if __name__ == "__main__":
    main()
