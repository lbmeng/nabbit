"""Check LLVM-MinGW runtime selection without needing a game build."""

from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
DLLS = ("libclang_rt.asan_dynamic-x86_64.dll", "libc++.dll", "libunwind.dll")


def main():
    cmake = sys.argv[1]
    with tempfile.TemporaryDirectory(prefix="nabbit-asan-") as directory:
        root = Path(directory).resolve() / "tool chain"
        target = root / "x86_64-w64-mingw32/bin"
        native = root / "bin"
        for folder in (native, target):
            folder.mkdir(parents=True)
        probe = root / "probe.cmake"
        probe.write_text(
            'include("${module}")\nnabbit_windows_asan_runtime(files)\n'
            'file(WRITE "${LLVM_MINGW_ROOT}/result" "${files}")\n',
            encoding="utf-8",
        )

        def check(expected):
            result = subprocess.run(
                [
                    cmake,
                    f"-Dmodule={(ROOT / 'cmake/WindowsAsan.cmake').as_posix()}",
                    f"-DLLVM_MINGW_ROOT={root.as_posix()}",
                    "-P",
                    probe,
                ],
                capture_output=True,
            )
            if expected is None:
                assert result.returncode and b"No complete LLVM-MinGW ASan runtime" in result.stderr
            else:
                assert result.returncode == 0, result.stderr
                paths = (root / "result").read_text(encoding="utf-8").split(";")
                assert [Path(path) for path in paths] == [expected / name for name in DLLS]

        for name in DLLS:
            (native / name).touch()
        check(native)
        (target / DLLS[0]).touch()
        check(native)
        (native / DLLS[0]).unlink()
        check(None)
        for name in DLLS[1:]:
            (target / name).touch()
        check(target)


if __name__ == "__main__":
    main()
