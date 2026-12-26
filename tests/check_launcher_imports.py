"""Check that the Windows standalone launcher imports only system libraries."""

import re
import subprocess
import sys


SYSTEM_DLLS = {
    "advapi32.dll",
    "bcrypt.dll",
    "cfgmgr32.dll",
    "comctl32.dll",
    "comdlg32.dll",
    "crypt32.dll",
    "gdi32.dll",
    "imm32.dll",
    "kernel32.dll",
    "kernelbase.dll",
    "msvcrt.dll",
    "ntdll.dll",
    "ole32.dll",
    "oleaut32.dll",
    "rpcrt4.dll",
    "setupapi.dll",
    "shell32.dll",
    "shlwapi.dll",
    "ucrtbase.dll",
    "user32.dll",
    "version.dll",
    "winhttp.dll",
    "winmm.dll",
    "ws2_32.dll",
}


def verify_imports(report):
    imports = {
        name.strip().lower() for name in re.findall(r"^[ \t]*Name:(.*)$", report, re.MULTILINE)
    }
    if not imports:
        raise ValueError("No PE imports reported for the launcher")
    unexpected = sorted(
        name
        for name in imports - SYSTEM_DLLS
        if not re.fullmatch(r"(?:api|ext)-ms-win-[a-z0-9-]+-l\d+-\d+-\d+\.dll", name)
    )
    if unexpected:
        raise ValueError("Unexpected launcher dependencies: " + ", ".join(unexpected))
    return sorted(imports)


if __name__ == "__main__":
    inspector, executable = sys.argv[1:]
    report = subprocess.check_output([inspector, "--coff-imports", executable], text=True)
    try:
        print("Windows launcher imports:", ", ".join(verify_imports(report)))
    except ValueError as error:
        raise SystemExit(str(error))
