"""Check the preparation workflow with synthetic imports and build outputs."""

from pathlib import Path
import shutil
import struct
import tempfile
import unittest
from unittest.mock import patch

from nabbit_tools.host import COMPILERS, GAME, WINDOWS
from nabbit_tools.preparation import Task, atomic_json, read_json
from nabbit_tools.process import Cancelled, PreparationError
from nabbit_tools.graphics_sdk import ABI, HOST, REQUIRED, SOURCE_FILES, source_identity
from nabbit_tools.preparation import file_digest
from prepare_game import PRODUCT_FILES, Preparation, request_paths


class WorkflowTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(prefix="nabbit-workflow-")
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.workspace = self.root / "准备 空格"
        self.source = self.root / "source"
        for name in ("src", "cmake", "tools/nabbit_tools", "third_party"):
            (self.source / name).mkdir(parents=True)
        (self.source / "CMakeLists.txt").write_text("synthetic source\n", encoding="utf-8")
        for name in (
            "tools/import_game.py",
            "tools/import_system_data.py",
            "tools/pack_romfs.py",
            "tools/nabbit_tools/importer.py",
            "tools/nabbit_tools/content_meta.py",
            "tools/nabbit_tools/package.py",
            "tools/nabbit_tools/nstool.py",
            "tools/nabbit_tools/nso.py",
        ):
            (self.source / name).write_text("# Synthetic import dependency\n", encoding="utf-8")
        self.game = self.root / "game"
        (self.game / "exefs").mkdir(parents=True)
        (self.game / "romfs").mkdir()
        for name in ("main", "sdk", "main.npdm"):
            (self.game / "exefs" / name).write_bytes(b"synthetic input " + name.encode())
        (self.game / "control.nacp").write_bytes(b"synthetic control")
        (self.game / "romfs/resource").write_bytes(b"synthetic resource")
        atomic_json(
            self.game / "import.json",
            {
                "schema_version": 1,
                "import_complete": True,
                "title_id": "0100ea80032ea000",
                "process": {"architecture": "aarch32"},
            },
        )
        compiler = self.root / "toolchain/bin"
        compiler.mkdir(parents=True)
        for name in COMPILERS:
            (compiler / name).write_bytes(b"synthetic compiler")
            (compiler / name).chmod(0o755)
        for name in ("cmake.exe", "ninja.exe", "nstool.exe", "base.nsp", "update.nsp", "prod.keys"):
            (self.root / name).write_bytes(b"synthetic test input")
        self.request = {
            "schema": 1,
            "game": str(self.game),
            "cmake": str(self.root / "cmake.exe"),
            "ninja": str(self.root / "ninja.exe"),
            "toolchain": str(compiler.parent),
            "jobs": 2,
        }
        self.commands = []
        self.fail_compile = False
        self.cancel_publish = False
        self.graphics_commands = 0
        self.collections = 0
        self.graphics_changes = {}
        self.cancel_graphics = False
        self.fail_system = False
        self.damage_system = False

    def collect(self, game, catalog, progress, check):
        self.collections += 1
        check()
        catalog.write_bytes(b"synthetic shader catalog")
        progress(operation="discover-shaders", completed=1, total=1, reused=0)
        return {"programs": 4, "shaders": 6}

    def command(self, task, arguments, **options):
        arguments = list(map(str, arguments))
        if "--prepare-graphics" in arguments:
            self.graphics_commands += 1
            if self.cancel_graphics:
                atomic_json(self.workspace / "cancel.json", {"run_id": task.run_id})
                task.check_cancelled()
            report = {
                "schema": 1,
                "status": "complete",
                "renderer": "a" * 64,
                "programs": 4,
                "ready": 4,
                "failed": 0,
                "unsupported": 0,
                "pipelines_created": 4,
                "cache_saved": True,
                "elapsed_ms": 1,
                "spirv_cache_hits": 0,
                "spirv_compiled": 6,
                "pipeline_cache_loaded_bytes": 0,
                "vendor_id": 1,
                "device_id": 2,
                "driver_version": 3,
                "api_version": 4,
                "pipeline_cache_uuid": "b" * 32,
            }
            report.update(self.graphics_changes)
            atomic_json(Path(arguments[-1]), report)
            options["poll"]()
            return
        self.commands.append(arguments)
        if "--output" in arguments:
            if self.fail_system:
                raise PreparationError("simulated firmware import failure")
            destination = Path(arguments[arguments.index("--output") + 1])
            destination.mkdir(parents=True)
            image = (
                b"broken"
                if self.damage_system
                else struct.pack("<10Q", 0x50, *([0] * 8), 0x50) + b"synthetic Mii"
            )
            (destination / "0100000000000802.bin").write_bytes(image)
            atomic_json(
                destination / "import.json",
                {
                    "schema": 1,
                    "archives": [
                        {
                            "data_id": "0100000000000802",
                            "image": "0100000000000802.bin",
                            "image_size": len(image),
                        }
                    ],
                },
            )
            return
        if "--out" in arguments:
            destination = Path(arguments[arguments.index("--out") + 1])
            shutil.copytree(self.game, destination)
            return
        if "-B" in arguments:
            build = Path(arguments[arguments.index("-B") + 1])
            build.mkdir(parents=True, exist_ok=True)
            (build / "CMakeCache.txt").write_text("synthetic cache\n", encoding="utf-8")
            (build / "build.ninja").write_text("synthetic rules\n", encoding="utf-8")
            return
        build = Path(arguments[arguments.index("--build") + 1])
        if self.fail_compile:
            raise PreparationError("simulated compiler failure")
        for name in (*PRODUCT_FILES, "licenses/runtime.txt"):
            target = build / name
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(b"synthetic runtime " + name.encode())
        (build / GAME).chmod(0o755)
        if not WINDOWS and any(
            arg.startswith("-DNABBIT_GRAPHICS_SDK=/") for arg in self.commands[-2]
        ):
            (build / "lib").mkdir(exist_ok=True)
            for name in ("libSDL3.so.0", "libshaderc.so.1"):
                (build / "lib" / name).write_bytes(b"synthetic library")

    def prepare(self, request=None):
        def notify(event):
            if (
                self.cancel_publish
                and event.get("stage") == "publish"
                and event.get("status") == "running"
            ):
                atomic_json(self.workspace / "cancel.json", {"run_id": event["run_id"]})

        with Task(self.workspace, notify) as task:
            with (
                patch.object(
                    task,
                    "command",
                    side_effect=lambda *args, **kwargs: self.command(task, *args, **kwargs),
                ),
                patch("nabbit_tools.graphics_preparation.use_yaz0_library"),
                patch("nabbit_tools.graphics_preparation.collect", side_effect=self.collect),
            ):
                return Preparation(request or self.request, task, self.source).run()

    def test_published_release_survives_moving_the_workspace(self):
        first = self.prepare()
        self.assertEqual(Path(first["directory"]).parent, Path("releases"))
        self.assertEqual(first["graphics"]["runtime"], "runtime")
        old_build = read_json(self.workspace / "prepare.json")["stages"]["compile"]["result"][
            "directory"
        ]
        self.workspace = self.workspace.rename(self.root / "moved installation")
        current = read_json(self.workspace / "current-build.json")
        self.assertEqual(current, first)
        self.assertTrue((self.workspace / current["directory"] / "generated/main.bin").is_file())
        rebuilt = self.prepare()
        self.assertTrue((self.workspace / rebuilt["directory"] / "generated/main.bin").is_file())
        build = read_json(self.workspace / "prepare.json")["stages"]["compile"]["result"][
            "directory"
        ]
        self.assertNotEqual(Path(old_build).name, Path(build).name)

    def test_complete_workflow_reuses_and_recovers_damaged_outputs(self):
        first = self.prepare()
        if WINDOWS:
            configure = self.commands[0]
            toolchain = self.source / "cmake/toolchains/llvm-mingw.cmake"
            self.assertIn(f"-DCMAKE_TOOLCHAIN_FILE={toolchain}", configure)
            self.assertIn(f"-DLLVM_MINGW_ROOT={self.request['toolchain']}", configure)
            self.assertIn("-DCMAKE_EXE_LINKER_FLAGS=-static", configure)
            self.assertFalse(any(arg.startswith("-DCMAKE_SYSROOT=") for arg in configure))
        else:
            configure = self.commands[0]
            drivers = Path(self.request["toolchain"]) / "bin"
            self.assertIn(f"-DCMAKE_C_COMPILER={drivers / 'clang'}", configure)
            self.assertIn(f"-DCMAKE_CXX_COMPILER={drivers / 'clang++'}", configure)
            self.assertFalse(
                any(
                    arg.startswith(("-DCMAKE_TOOLCHAIN_FILE=", "-DLLVM_MINGW_ROOT="))
                    for arg in configure
                )
            )
        self.assertTrue(first["graphics_prepared"])
        self.assertEqual(len(self.commands), 2)
        self.assertEqual(self.prepare(), first)
        self.assertEqual(self.collections, 1)
        self.assertEqual(self.graphics_commands, 2)
        self.assertEqual(len(self.commands), 2)
        built = Path(
            read_json(self.workspace / "prepare.json")["stages"]["compile"]["result"]["directory"]
        )
        (built / GAME).write_bytes(b"corrupt newer output")
        self.assertEqual(self.prepare(), first)
        self.assertEqual(len(self.commands), 4)
        (self.workspace / first["directory"] / "generated/romfs.bin").write_bytes(
            b"corrupt published resource"
        )
        repaired = self.prepare()
        self.assertNotEqual(repaired["directory"], first["directory"])
        self.assertEqual(len(self.commands), 4)
        self.assertEqual(read_json(self.workspace / "current-build.json"), repaired)
        self.assertEqual(read_json(self.workspace / "previous-build.json"), first)

    @unittest.skipIf(WINDOWS, "Native Clang drivers")
    def test_linux_preserves_compiler_driver_names_and_republishes_lost_mode(self):
        root = Path(self.request["toolchain"])
        (root / "bin/clang++").unlink()
        (root / "bin/clang++").symlink_to("clang")
        (root / "bin/unrelated").symlink_to("not-installed")
        first = self.prepare()
        self.assertIn(f"-DCMAKE_CXX_COMPILER={root / 'bin/clang++'}", self.commands[0])
        self.assertFalse(any("mingw" in arg or "-static" in arg for arg in self.commands[0]))
        binary = self.workspace / first["directory"] / GAME
        self.assertTrue(binary.stat().st_mode & 0o100)
        binary.chmod(0o644)
        repaired = self.prepare()
        self.assertNotEqual(repaired["directory"], first["directory"])
        self.assertTrue((self.workspace / repaired["directory"] / GAME).stat().st_mode & 0o100)
        self.assertEqual(len(self.commands), 2)

    def test_failed_rebuild_preserves_published_release(self):
        first = self.prepare()
        before = (self.workspace / "current-build.json").read_bytes()
        (self.source / "src/change.c").write_text("/* New source input */\n", encoding="utf-8")
        self.fail_compile = True
        with self.assertRaisesRegex(PreparationError, "compiler failure"):
            self.prepare()
        self.assertEqual((self.workspace / "current-build.json").read_bytes(), before)
        self.assertTrue((self.workspace / first["directory"] / GAME).is_file())
        self.fail_compile = False
        self.prepare()

    def test_cancel_before_publication_preserves_current_pointer(self):
        first = self.prepare()
        (self.workspace / first["directory"] / GAME).write_bytes(b"changed")
        self.cancel_publish = True
        with self.assertRaises(Cancelled):
            self.prepare()
        self.assertEqual(read_json(self.workspace / "current-build.json"), first)
        self.cancel_publish = False
        self.assertNotEqual(self.prepare()["directory"], first["directory"])

    def test_package_request_uses_existing_importer_and_caches_valid_import(self):
        request = dict(self.request)
        request.pop("game")
        request.update(
            source=str(self.root / "base.nsp"),
            update=str(self.root / "update.nsp"),
            keys=str(self.root / "prod.keys"),
            nstool=str(self.root / "nstool.exe"),
        )
        first = self.prepare(request)
        self.assertEqual(len(self.commands), 3)
        self.assertIn("--update", self.commands[0])
        self.assertEqual(self.prepare(request), first)
        self.assertEqual(len(self.commands), 3)

    def system_request(self):
        firmware = self.root / "firmware.zip"
        firmware.write_bytes(b"synthetic firmware input")
        return dict(
            self.request,
            firmware=str(firmware),
            keys=str(self.root / "prod.keys"),
            nstool=str(self.root / "nstool.exe"),
        )

    def test_optional_system_resources_are_published_and_removed_without_recompiling(self):
        fallback = self.prepare()
        request = self.system_request()
        supplied = self.prepare(request)
        self.assertEqual(len(self.commands), 3)
        name = "generated/system/0100000000000802.bin"
        self.assertIn(name, supplied["files"])
        self.assertNotIn(name, fallback["files"])
        self.assertTrue((self.workspace / supplied["directory"] / name).is_file())
        self.assertEqual(self.prepare(request), supplied)
        self.assertEqual(len(self.commands), 3)
        removed = self.prepare()
        self.assertEqual(removed["files"], fallback["files"])
        self.assertFalse((self.workspace / removed["directory"] / "generated/system").exists())
        self.assertEqual(read_json(self.workspace / "previous-build.json"), supplied)

    def test_system_import_damage_recovers_and_bad_import_preserves_current_release(self):
        request = self.system_request()
        first = self.prepare(request)
        state = read_json(self.workspace / "prepare.json")
        system = Path(state["stages"]["import-system"]["result"]["directory"])
        (system / "0100000000000802.bin").write_bytes(b"corrupt")
        self.fail_system = True
        with self.assertRaisesRegex(PreparationError, "firmware import failure"):
            self.prepare(request)
        self.assertEqual(read_json(self.workspace / "current-build.json"), first)
        self.fail_system, self.damage_system = False, True
        with self.assertRaisesRegex(PreparationError, "image size"):
            self.prepare(request)
        self.assertEqual(read_json(self.workspace / "current-build.json"), first)
        self.damage_system = False
        self.assertEqual(self.prepare(request), first)
        (self.workspace / first["directory"] / "generated/system/0100000000000802.bin").write_bytes(
            b"corrupt"
        )
        repaired = self.prepare(request)
        self.assertEqual(repaired["files"], first["files"])
        self.assertNotEqual(repaired["directory"], first["directory"])

    def test_imported_games_require_keys_only_when_firmware_is_selected(self):
        request = self.system_request()
        self.assertIn("firmware", request_paths(request)[0])
        for key in ("keys", "nstool"):
            missing = dict(request)
            del missing[key]
            with self.assertRaisesRegex(PreparationError, "Missing"):
                request_paths(missing)
        request.pop("firmware")
        with self.assertRaisesRegex(PreparationError, "Package options"):
            request_paths(request)

    def test_invalid_requests_do_not_start_a_command(self):
        for change in (
            {"schema": 2},
            {"jobs": 0},
            {"jobs": True},
            {"cmake": "relative"},
            {"source": str(self.root / "base.nsp")},
            {"unknown": "field"},
        ):
            request = dict(self.request, **change)
            with self.assertRaises(PreparationError):
                request_paths(request)
        self.assertEqual(self.commands, [])

    def test_incomplete_import_does_not_change_the_current_build(self):
        first = self.prepare()
        (self.game / ".import-incomplete").touch()
        with self.assertRaisesRegex(PreparationError, "incomplete"):
            self.prepare()
        self.assertEqual(read_json(self.workspace / "current-build.json"), first)

    def test_escaped_cached_release_is_not_reused(self):
        first = self.prepare()
        outside = self.root / "outside"
        shutil.copytree(self.workspace / first["directory"], outside)
        state = read_json(self.workspace / "prepare.json")
        state["stages"]["publish"]["result"]["directory"] = str(outside)
        atomic_json(self.workspace / "prepare.json", state)
        second = self.prepare()
        self.assertTrue(
            (self.workspace / second["directory"]).is_relative_to(self.workspace / "releases")
        )
        self.assertNotEqual(second["directory"], str(outside))

    def test_failed_or_incomplete_graphics_does_not_activate_a_release(self):
        first = self.prepare()
        for changes in (
            {"status": "failed", "ready": 3, "failed": 1},
            {"cache_saved": False},
            {"ready": 3},
            {"pipelines_created": 0},
            {"ready": True},
            {"renderer": "bad"},
        ):
            self.graphics_changes = changes
            with self.assertRaises(PreparationError):
                self.prepare()
            self.assertEqual(read_json(self.workspace / "current-build.json"), first)
        self.graphics_changes = {}
        self.assertEqual(self.prepare(), first)

    def test_cancelled_graphics_can_retry_without_losing_the_current_build(self):
        first = self.prepare()
        self.cancel_graphics = True
        with self.assertRaises(Cancelled):
            self.prepare()
        self.assertEqual(read_json(self.workspace / "current-build.json"), first)
        self.cancel_graphics = False
        self.assertEqual(self.prepare(), first)

    def test_catalog_corruption_and_device_changes_are_checked(self):
        first = self.prepare()
        state = read_json(self.workspace / "prepare.json")
        Path(state["stages"]["collect-shaders"]["result"]["catalog"]).write_bytes(b"corrupt")
        self.graphics_changes = {"driver_version": 7, "pipeline_cache_uuid": "c" * 32}
        second = self.prepare()
        self.assertEqual(self.collections, 2)
        self.assertEqual(self.graphics_commands, 2)
        self.assertEqual(second["directory"], first["directory"])
        self.assertEqual(second["graphics"]["driver_version"], 7)
        self.assertFalse((self.workspace / "previous-build.json").exists())

    def test_sdk_inputs_are_verified_and_forwarded_to_cmake(self):
        sdk = self.root / "graphics SDK"
        files = {}
        for name in REQUIRED[HOST]:
            path = sdk / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b"synthetic SDK file")
            files[name] = {"size": path.stat().st_size, "sha256": file_digest(path)}
        for name in SOURCE_FILES[HOST]:
            (self.source / "cmake" / name).write_text("# Pinned test input\n", encoding="utf-8")
        atomic_json(
            sdk / "graphics-sdk.json",
            {
                "schema": 1,
                "abi": ABI[HOST],
                "source": source_identity(self.source),
                "files": files,
                "compiler_sha256": file_digest(
                    Path(self.request["toolchain"]) / "bin" / COMPILERS[0]
                ),
            },
        )
        request = dict(self.request, graphics_sdk=str(sdk))
        first = self.prepare(request)
        self.assertIn(f"-DNABBIT_GRAPHICS_SDK={sdk}", self.commands[0])
        if WINDOWS:
            self.assertIn("-DNABBIT_FETCH_VULKAN_HEADERS=OFF", self.commands[0])
        else:
            self.assertIn("lib/libSDL3.so.0", first["files"])
            self.assertIn("lib/libshaderc.so.1", first["files"])
        self.assertFalse(
            any(arg.startswith("-DNABBIT_GRAPHICS_DEPS_DIR=") for arg in self.commands[0])
        )
        self.assertEqual(self.prepare(request), first)
        (sdk / "include/shaderc/shaderc.h").write_bytes(b"damaged SDK")
        with self.assertRaisesRegex(PreparationError, "damaged"):
            self.prepare(request)
        self.assertEqual(read_json(self.workspace / "current-build.json"), first)
        with self.assertRaises(PreparationError):
            request_paths(dict(request, graphics_deps=str(self.root)))


if __name__ == "__main__":
    unittest.main()
