"""Check shader cache inputs with a compiler-free CMake project."""

from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def main():
    cmake, generator = sys.argv[1:]
    with tempfile.TemporaryDirectory(prefix="nabbit-stamp-") as work:
        source = Path(work) / "test project"
        build = Path(work) / "build"
        (source / "cmake").mkdir(parents=True)
        for module in (ROOT / "cmake").glob("*.cmake"):
            shutil.copyfile(module, source / "cmake" / module.name)
        graphics = source / "src/game/graphics"
        nvn = source / "third_party/mhgu/runtime/nvn"
        graphics.mkdir(parents=True)
        nvn.mkdir(parents=True)
        for header in (graphics.parent / "rt.h", nvn.parent / "config.h", nvn / "shared.h"):
            header.touch()
        shader = nvn / "shader.c"
        shader.touch()
        for platform in ("linux", "windows"):
            (graphics / f"desktop_{platform}.c").touch()
        (source / "CMakeLists.txt").write_text(
            "cmake_minimum_required(VERSION 3.24)\n"
            "project(Identity NONE)\n"
            'set(GAME_BACKEND "${CMAKE_SOURCE_DIR}/third_party/mhgu")\n'
            'set(NABBIT_RENDERER_SOURCES "${GAME_BACKEND}/runtime/nvn/shader.c" '
            '"src/game/graphics/desktop_${selected}.c")\n'
            "include(cmake/ShaderIdentity.cmake)\n"
            'file(WRITE "${CMAKE_BINARY_DIR}/stamp" "${NABBIT_SHADER_ID}")\n',
            encoding="utf-8",
        )

        def stamp(selected):
            subprocess.run(
                [cmake, "-G", generator, "-S", source, "-B", build, f"-Dselected={selected}"],
                check=True,
                stdout=subprocess.DEVNULL,
            )
            return (build / "stamp").read_text(encoding="ascii")

        for selected, other in (("linux", "windows"), ("windows", "linux")):
            baseline = stamp(selected)
            assert len(baseline) == 64
            (graphics / f"desktop_{other}.c").write_text(
                f"// Unused by {selected}\n", encoding="ascii"
            )
            assert stamp(selected) == baseline
            with (source / "cmake/GameGraphicsTests.cmake").open("a", encoding="ascii") as stream:
                stream.write("# Test-only change\n")
            assert stamp(selected) == baseline
            with (graphics / f"desktop_{selected}.c").open("a", encoding="ascii") as stream:
                stream.write("// Active desktop backend\n")
            active = stamp(selected)
            assert active != baseline
            with shader.open("a", encoding="ascii") as stream:
                stream.write("// Renderer change\n")
            assert stamp(selected) != active


if __name__ == "__main__":
    main()
