"""Keep the launcher configuration ABI identical on ELF and PE."""

import subprocess
import sys

EXPECTED = {
    "nabbit_setting_get",
    "nabbit_setting_set",
    "nabbit_profiles_load",
    "nabbit_profile_create",
    "nabbit_profile_rename",
    "nabbit_profile_select",
}


def main():
    platform, tool, library = sys.argv[1:]
    if platform == "Windows":
        output = subprocess.check_output([tool, "--coff-exports", library], text=True)
        names = {
            line.split()[-1] for line in output.splitlines() if line.strip().startswith("Name:")
        }
    else:
        output = subprocess.check_output([tool, "-D", "--defined-only", library], text=True)
        names = {line.split()[-1] for line in output.splitlines() if line.strip()}
    if names != EXPECTED:
        raise SystemExit(
            f"Missing exports {sorted(EXPECTED - names)}, unexpected {sorted(names - EXPECTED)}"
        )


if __name__ == "__main__":
    main()
