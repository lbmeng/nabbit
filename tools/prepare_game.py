"""Prepare a native game build and publish a verified local release."""

import argparse
import json
import os
from pathlib import Path
import shutil
import stat
import struct
import sys
import time

# The native launcher starts the worker with isolated Python imports
if __name__ == "__main__":
    sys.path.insert(0, str(Path(__file__).resolve().parent))

from nabbit_tools.content_meta import NABBIT_TITLE_ID
from nabbit_tools.host import COMPILERS, DECODER, GAME, WINDOWS
from nabbit_tools.preparation import Task, file_digest, fingerprint, read_json
from nabbit_tools.process import Cancelled, PreparationError
from nabbit_tools.graphics_preparation import prepare_graphics
from nabbit_tools.graphics_sdk import verify_sdk
from nabbit_tools.releases import activate_release

SOURCE_ROOT = Path(__file__).resolve().parents[1]
FIELDS = {
    "schema",
    "game",
    "source",
    "update",
    "keys",
    "nstool",
    "cmake",
    "ninja",
    "firmware",
    "toolchain",
    "jobs",
    "graphics_deps",
    "vulkan_headers",
    "graphics_sdk",
}
PRODUCT_FILES = (
    GAME,
    DECODER,
    "generated/main.bin",
    "generated/sdk.bin",
    "generated/romfs.bin",
    "generated/mii_fallback.bin",
    "MHGURecomp-LICENSE.txt",
)


def compiler_options(source, root):
    if WINDOWS:
        return [
            "-DCMAKE_EXE_LINKER_FLAGS=-static",
            f"-DCMAKE_TOOLCHAIN_FILE={source / 'cmake/toolchains/llvm-mingw.cmake'}",
            f"-DLLVM_MINGW_ROOT={root}",
        ]
    arguments = [
        f"-DCMAKE_C_COMPILER={root / 'bin' / COMPILERS[0]}",
        f"-DCMAKE_CXX_COMPILER={root / 'bin' / COMPILERS[1]}",
    ]
    if (root / "sysroot").is_dir():
        arguments += [
            f"-DCMAKE_SYSROOT={root / 'sysroot'}",
            f"-DCMAKE_AR={root / 'bin/ar'}",
            f"-DCMAKE_RANLIB={root / 'bin/ranlib'}",
            "-DCMAKE_EXE_LINKER_FLAGS=-fuse-ld=lld",
            "-DCMAKE_SHARED_LINKER_FLAGS=-fuse-ld=lld",
        ]
    return arguments


def request_paths(request):
    if (
        not isinstance(request, dict)
        or set(request) - FIELDS
        or type(request.get("schema")) is not int
        or request["schema"] != 1
    ):
        raise PreparationError("Unsupported preparation request schema or fields")
    if bool(request.get("game")) == bool(request.get("source")):
        raise PreparationError("Select an imported game directory or a source package")
    if request.get("game") and (
        request.get("update")
        or (not request.get("firmware") and any(request.get(name) for name in ("keys", "nstool")))
    ):
        raise PreparationError("Package options cannot be used with an imported game directory")
    if request.get("graphics_sdk") and (
        request.get("graphics_deps") or request.get("vulkan_headers")
    ):
        raise PreparationError("A graphics SDK replaces graphics_deps and vulkan_headers")
    required = {"cmake", "ninja", "toolchain", "game" if request.get("game") else "source"}
    if request.get("source") or request.get("firmware"):
        required.update(("keys", "nstool"))
    paths = {}
    for name in FIELDS - {"schema", "jobs"}:
        value = request.get(name)
        if not value:
            if name in required:
                raise PreparationError(f"Missing preparation option: {name}")
            continue
        if not isinstance(value, str) or not Path(value).is_absolute():
            raise PreparationError(f"{name} must be an absolute path")
        path = Path(value).resolve()
        if name == "firmware":
            if not path.is_dir() and not path.is_file():
                raise PreparationError("firmware must name a ZIP file or NCA directory")
            paths[name] = path
            continue
        directory = name in {"game", "toolchain", "graphics_deps", "vulkan_headers", "graphics_sdk"}
        if name != "graphics_deps" and not (path.is_dir() if directory else path.is_file()):
            raise PreparationError(
                f"{name} does not name an existing {'directory' if directory else 'file'}"
            )
        if name == "graphics_deps" and path.exists() and not path.is_dir():
            raise PreparationError("graphics_deps must name a directory")
        paths[name] = path
    jobs = request.get("jobs", min(8, os.cpu_count() or 1))
    if type(jobs) is not int or not 1 <= jobs <= 64:
        raise PreparationError("jobs must be an integer between 1 and 64")
    for name in COMPILERS:
        compiler = paths["toolchain"] / "bin" / name
        if not compiler.is_file() or (not WINDOWS and not os.access(compiler, os.X_OK)):
            raise PreparationError(f"Missing or unusable compiler: {compiler}")
    if not WINDOWS and ("graphics_deps" in paths or "vulkan_headers" in paths):
        raise PreparationError("Linux builds use a graphics SDK or native system dependencies")
    if "vulkan_headers" in paths and not (paths["vulkan_headers"] / "vulkan/vulkan.h").is_file():
        raise PreparationError("vulkan_headers does not contain vulkan/vulkan.h")
    return paths, jobs


def tree_files(root, skip=()):
    root = Path(root)
    pending, result = [root], []
    while pending:
        path = pending.pop()
        info = path.lstat()
        if stat.S_ISLNK(info.st_mode) or getattr(info, "st_file_attributes", 0) & 0x400:
            raise PreparationError(f"Preparation inputs must not contain links: {path.name}")
        if stat.S_ISDIR(info.st_mode):
            pending.extend(child for child in path.iterdir() if child.name not in skip)
        elif stat.S_ISREG(info.st_mode):
            result.append(path)
        else:
            raise PreparationError(f"Preparation input is not a regular file: {path.name}")
        if len(pending) + len(result) > 1000000:
            raise PreparationError("Preparation input has too many files")
    return sorted(result)


def inventory(root, paths, task=None, label="files"):
    result = {}
    total = len(paths)
    last_report = 0
    for count, path in enumerate(paths, 1):
        if task:
            task.check_cancelled()
        info = path.lstat()
        if not stat.S_ISREG(info.st_mode) or getattr(info, "st_file_attributes", 0) & 0x400:
            raise PreparationError(f"Preparation input is not a regular file: {path.name}")
        result[path.relative_to(root).as_posix()] = {
            "size": info.st_size,
            "sha256": file_digest(path, task.check_cancelled if task else lambda: None),
        }
        now = time.monotonic()
        if task and (now - last_report >= 0.25 or count == total):
            task.emit("progress", operation=label, completed=count, total=total)
            last_report = now
    return result


def game_inventory(game, task=None):
    if (game / ".import-incomplete").exists():
        raise PreparationError("The selected game import is incomplete")
    manifest = read_json(game / "import.json")
    if (
        not isinstance(manifest, dict)
        or type(manifest.get("schema_version")) is not int
        or manifest["schema_version"] != 1
        or manifest.get("import_complete") is not True
        or manifest.get("title_id") != f"{NABBIT_TITLE_ID:016x}"
        or not isinstance(manifest.get("process"), dict)
        or manifest["process"].get("architecture") != "aarch32"
    ):
        raise PreparationError(
            "The selected directory is not a completed NSMBU Deluxe AArch32 import"
        )
    required = [
        game / name
        for name in ("import.json", "control.nacp", "exefs/main", "exefs/sdk", "exefs/main.npdm")
    ]
    if any(not path.is_file() for path in required) or not (game / "romfs").is_dir():
        raise PreparationError("The game import is missing required files")
    paths = [
        game / "import.json",
        game / "control.nacp",
        *tree_files(game / "exefs"),
        *tree_files(game / "romfs"),
    ]
    return inventory(game, sorted(paths), task, "check-game")


def system_inventory(directory, task=None):
    paths = tree_files(directory)
    if {path.relative_to(directory).as_posix() for path in paths} != {
        "import.json",
        "0100000000000802.bin",
    }:
        raise PreparationError(
            "System resources must contain only the imported MiiModel image and manifest"
        )
    manifest = read_json(directory / "import.json")
    archives = manifest.get("archives") if isinstance(manifest, dict) else None
    if (
        not isinstance(manifest, dict)
        or manifest.get("schema") != 1
        or not isinstance(archives, list)
        or len(archives) != 1
        or not isinstance(archives[0], dict)
        or archives[0].get("data_id") != "0100000000000802"
        or archives[0].get("image") != "0100000000000802.bin"
    ):
        raise PreparationError("Invalid MiiModel import manifest")
    image = directory / "0100000000000802.bin"
    size = image.stat().st_size
    if not 0x50 <= size <= 256 * 1024 * 1024 or archives[0].get("image_size") != size:
        raise PreparationError("Invalid MiiModel image size")
    with image.open("rb") as stream:
        header = struct.unpack("<10Q", stream.read(0x50))
    if (
        header[0] != 0x50
        or header[9] > size
        or any(header[i] > size or header[i + 1] > size - header[i] for i in range(1, 9, 2))
    ):
        raise PreparationError("Invalid MiiModel RomFS bounds")
    return inventory(directory, paths, task, "check-system")


def product_inventory(directory, task=None, *, include_system=True):
    paths = [directory / name for name in PRODUCT_FILES]
    paths += tree_files(directory / "licenses")
    if not WINDOWS and (directory / "lib").exists():
        libraries = tree_files(directory / "lib")
        if {path.relative_to(directory / "lib").as_posix() for path in libraries} != {
            "libSDL3.so.0",
            "libshaderc.so.1",
        }:
            raise PreparationError("The game has missing or unexpected shared libraries")
        paths += libraries
    system = directory / "generated/system"
    if include_system and system.exists():
        system_inventory(system, task)
        paths += tree_files(system)
    if any(not path.is_file() or not path.stat().st_size for path in paths):
        raise PreparationError("The build is missing required runtime files")
    if os.name != "nt" and not os.access(directory / GAME, os.X_OK):
        raise PreparationError(
            "The game binary is not executable; check permissions and mount options"
        )
    return inventory(directory, sorted(paths), task, "check-build")


class Preparation:
    def __init__(self, request, task, source_root=SOURCE_ROOT):
        self.paths, self.jobs = request_paths(request)
        self.task = task
        self.root = task.root
        self.source_root = Path(source_root).resolve()
        if self.root == self.source_root:
            raise PreparationError("Use a separate preparation workspace")
        for name in ("src", "tools", "cmake", "third_party"):
            if self.root.is_relative_to(self.source_root / name):
                raise PreparationError("The preparation workspace cannot be inside source inputs")
        if "game" in self.paths and self.root.is_relative_to(self.paths["game"]):
            raise PreparationError("The preparation workspace cannot be inside the selected game")
        if "firmware" in self.paths and self.root.is_relative_to(self.paths["firmware"]):
            raise PreparationError(
                "The preparation workspace cannot be inside the selected firmware"
            )

    def owned(self, path, category):
        return Path(path).resolve().is_relative_to(self.root / category)

    def valid_import(self, result):
        path = Path(result["directory"])
        return (
            self.owned(path, "imports")
            and fingerprint(game_inventory(path, self.task)) == result["content"]
        )

    def import_game(self):
        if "game" in self.paths:
            return self.paths["game"]
        identity = {
            name: file_digest(self.paths[name], self.task.check_cancelled)
            for name in ("source", "update", "nstool")
            if name in self.paths
        }
        importer_files = [self.source_root / "tools/import_game.py"]
        importer_files += [
            self.source_root / "tools/nabbit_tools" / name
            for name in ("importer.py", "content_meta.py", "package.py", "nstool.py", "nso.py")
        ]
        identity["importer"] = inventory(self.source_root, importer_files)

        def action():
            self.task.check_cancelled()
            destination = self.root / "imports" / self.task.run_id
            scratch = self.root / "scratch" / self.task.run_id
            if not self.owned(destination, "imports") or not self.owned(scratch, "scratch"):
                raise PreparationError("Import directories escape the preparation workspace")
            destination.parent.mkdir(exist_ok=True)
            scratch.parent.mkdir(exist_ok=True)
            required_space = (
                sum(
                    self.paths[name].stat().st_size
                    for name in ("source", "update")
                    if name in self.paths
                )
                * 3
            )
            if shutil.disk_usage(self.root).free < required_space:
                raise PreparationError(
                    "Insufficient workspace space for package extraction; free space and retry"
                )
            arguments = [
                sys.executable,
                "-B",
                self.source_root / "tools/import_game.py",
                self.paths["source"],
                "--out",
                destination,
                "--keys",
                self.paths["keys"],
                "--nstool",
                self.paths["nstool"],
                "--work-dir",
                scratch,
            ]
            if "update" in self.paths:
                arguments += ["--update", self.paths["update"]]
            self.task.command(arguments, cwd=self.source_root)
            return {
                "directory": str(destination),
                "content": fingerprint(game_inventory(destination, self.task)),
            }

        return Path(self.task.stage("import", identity, action, self.valid_import)["directory"])

    def valid_build(self, result):
        path = Path(result["directory"])
        return (
            self.owned(path, "builds")
            and product_inventory(path, self.task, include_system=False) == result["files"]
        )

    def valid_release(self, result):
        path = Path(result["directory"])
        return (
            self.owned(path, "releases") and product_inventory(path, self.task) == result["files"]
        )

    def import_system(self):
        if "firmware" not in self.paths:
            return None
        source = self.paths["firmware"]
        dependencies = [
            self.source_root / "tools/import_system_data.py",
            self.source_root / "tools/pack_romfs.py",
        ]
        dependencies += [
            self.source_root / "tools/nabbit_tools" / name
            for name in ("importer.py", "nstool.py", "package.py")
        ]

        def source_inventory():
            paths = tree_files(source) if source.is_dir() else [source]
            if len(paths) > 4096:
                raise PreparationError("Firmware contains too many files")
            return inventory(
                source if source.is_dir() else source.parent, paths, self.task, "check-system"
            )

        inputs = source_inventory()
        identity = {
            "source": inputs,
            "importer": inventory(self.source_root, dependencies),
            "nstool": file_digest(self.paths["nstool"]),
        }

        def action():
            destination = self.root / "systems" / self.task.run_id
            scratch = self.root / "scratch" / (self.task.run_id + "-system")
            if not self.owned(destination, "systems") or not self.owned(scratch, "scratch"):
                raise PreparationError("System import directories escape the preparation workspace")
            required = sum(item["size"] for item in inputs.values()) * 3 + 64 * 1024 * 1024
            if shutil.disk_usage(self.root).free < required:
                raise PreparationError("Insufficient space for firmware resource extraction")
            self.task.command(
                [
                    sys.executable,
                    "-B",
                    self.source_root / "tools/import_system_data.py",
                    source,
                    "--keys",
                    self.paths["keys"],
                    "--nstool",
                    self.paths["nstool"],
                    "--output",
                    destination,
                    "--work",
                    scratch,
                ],
                cwd=self.source_root,
            )
            return {
                "directory": str(destination),
                "files": system_inventory(destination, self.task),
            }

        def valid(result):
            path = Path(result["directory"])
            return (
                self.owned(path, "systems") and system_inventory(path, self.task) == result["files"]
            )

        result = self.task.stage("import-system", identity, action, valid)
        if source_inventory() != inputs:
            raise PreparationError(
                "Firmware inputs changed during import; retry with stable inputs"
            )
        return result

    def build(self, game, content):
        source_files = [self.source_root / "CMakeLists.txt"]
        for name in ("src", "cmake", "tools", "third_party"):
            source_files += tree_files(self.source_root / name, skip=("__pycache__", ".git"))
        source = fingerprint(
            inventory(self.source_root, sorted(source_files), self.task, "check-source")
        )
        root = self.paths["toolchain"]
        if WINDOWS:
            toolchain = fingerprint(
                inventory(root, tree_files(root / "bin"), self.task, "check-toolchain")
            )
        elif (root / "sysroot").is_dir():
            toolchain = fingerprint(inventory(root, tree_files(root), self.task, "check-toolchain"))
        else:
            # A distribution Clang installation may live in /usr/bin and use
            # symlinks. Hash just the two drivers and keep their invocation names.
            toolchain = fingerprint(
                {
                    name: file_digest(root / "bin" / name, self.task.check_cancelled)
                    for name in COMPILERS
                }
            )
        tools = {
            name: {"path": str(self.paths[name]), "sha256": file_digest(self.paths[name])}
            for name in ("cmake", "ninja")
        }
        tools.update(
            toolchain=toolchain,
            toolchain_path=str(self.paths["toolchain"]),
            python=sys.executable,
            python_version=sys.version,
        )
        # CMake caches the absolute build directory
        location = {
            "workspace": str(self.root),
            "game": str(game),
            "content": content,
            "tools": tools,
        }
        build = self.root / "builds" / fingerprint(location)[:24]
        if not self.owned(build, "builds"):
            raise PreparationError("Build directory escapes the preparation workspace")
        previous = self.task.state["stages"].get("compile", {})
        repair = build.exists()
        if previous.get("status") == "complete" and previous["result"].get("directory") == str(
            build
        ):
            try:
                repair = not self.valid_build(previous["result"])
            except (OSError, KeyError, PreparationError):
                repair = True
        identity = {"source": source, "game": str(game), "content": content, "tools": tools}
        for name in ("graphics_deps", "vulkan_headers"):
            if name in self.paths:
                identity[name] = str(self.paths[name])
        if "vulkan_headers" in self.paths:
            identity["headers"] = fingerprint(
                inventory(self.paths["vulkan_headers"], tree_files(self.paths["vulkan_headers"]))
            )
        if "graphics_sdk" in self.paths:
            identity["graphics_sdk"] = verify_sdk(
                self.paths["graphics_sdk"],
                self.source_root,
                root / "bin" / COMPILERS[0],
                self.task.check_cancelled,
            )

        def configure():
            # Recreate generated inputs when configuration or output validation changes
            discarded = ["generated/recompile.json"]
            if repair:
                discarded += list(PRODUCT_FILES)
            for relative in discarded:
                path = build / relative
                if not path.resolve().is_relative_to(build.resolve()):
                    raise PreparationError("Generated output escapes its build directory")
                path.unlink(missing_ok=True)
            arguments = [
                self.paths["cmake"],
                "-S",
                self.source_root,
                "-B",
                build,
                "-G",
                "Ninja",
                "-DCMAKE_BUILD_TYPE=Release",
                "-DBUILD_TESTING=OFF",
                "-DNABBIT_GAME_ASAN=OFF",
                "-DCMAKE_C_FLAGS=",
                "-DCMAKE_CXX_FLAGS=",
                f"-DCMAKE_MAKE_PROGRAM={self.paths['ninja']}",
                f"-DPython3_EXECUTABLE={sys.executable}",
                f"-DNABBIT_GAME_DIR={game}",
            ]
            arguments += compiler_options(self.source_root, root)
            arguments.append(f"-DNABBIT_GRAPHICS_SDK={self.paths.get('graphics_sdk', '')}")
            if WINDOWS and "graphics_sdk" in self.paths:
                arguments.append("-DNABBIT_FETCH_VULKAN_HEADERS=OFF")
            elif WINDOWS:
                graphics = self.paths.get(
                    "graphics_deps", self.root / "dependencies" / toolchain[:16]
                )
                arguments.append(f"-DNABBIT_GRAPHICS_DEPS_DIR={graphics}")
                if "vulkan_headers" in self.paths:
                    arguments += [
                        "-DNABBIT_FETCH_VULKAN_HEADERS=OFF",
                        f"-DNABBIT_VULKAN_INCLUDE_DIR={self.paths['vulkan_headers']}",
                    ]
                else:
                    arguments += ["-DNABBIT_FETCH_VULKAN_HEADERS=ON"]
            self.task.command(arguments, cwd=self.source_root)
            return {
                "directory": str(build),
                "cache": file_digest(build / "CMakeCache.txt"),
                "rules": file_digest(build / "build.ninja"),
            }

        def configured(result):
            return (
                result.get("directory") == str(build)
                and file_digest(build / "CMakeCache.txt") == result["cache"]
                and file_digest(build / "build.ninja") == result["rules"]
            )

        self.task.stage("configure", identity, configure, configured, reuse=not repair)

        def compile_game():
            self.task.command(
                [
                    self.paths["cmake"],
                    "--build",
                    build,
                    "--target",
                    "nabbit-game",
                    "nabbit-yaz0",
                    "--parallel",
                    str(self.jobs),
                ],
                cwd=self.source_root,
            )
            return {
                "directory": str(build),
                "files": product_inventory(build, self.task, include_system=False),
            }

        result = self.task.stage(
            "compile", identity, compile_game, self.valid_build, reuse=not repair
        )
        if (
            fingerprint(
                inventory(self.source_root, sorted(source_files), self.task, "verify-source")
            )
            != source
        ):
            raise PreparationError(
                "Source inputs changed during preparation; retry with stable inputs"
            )
        return result

    def publish(self, built, system=None):
        files = dict(built["files"])
        if system:
            files.update(
                {"generated/system/" + name: value for name, value in system["files"].items()}
            )
        identity = {"files": files, "format": 1}

        def action():
            total = sum(entry["size"] for entry in files.values())
            if shutil.disk_usage(self.root).free < total + 64 * 1024 * 1024:
                raise PreparationError(
                    "Insufficient space to publish the build while retaining the previous release"
                )
            destination = self.root / "releases" / self.task.run_id
            if not self.owned(destination, "releases"):
                raise PreparationError("Release directory escapes the preparation workspace")
            destination.mkdir(parents=True)
            for name in files:
                relative = Path(name)
                if relative.is_absolute() or ".." in relative.parts:
                    raise PreparationError("Invalid runtime output path")
                source = (
                    Path(system["directory"]) / relative.name
                    if name.startswith("generated/system/")
                    else Path(built["directory"]) / relative
                )
                target = destination / relative
                target.parent.mkdir(parents=True, exist_ok=True)
                with source.open("rb") as reader, target.open("xb") as writer:
                    while block := reader.read(4 * 1024 * 1024):
                        self.task.check_cancelled()
                        writer.write(block)
                    if os.name != "nt" and name == GAME:
                        os.fchmod(writer.fileno(), 0o755)
                    writer.flush()
                    os.fsync(writer.fileno())
            return {"directory": str(destination), "files": files}

        return self.task.stage("publish", identity, action, self.valid_release)

    def activate(self, result):
        activate_release(self.root, result)

    def run(self):
        system = self.import_system()
        game = self.import_game()
        content = fingerprint(game_inventory(game, self.task))
        built = self.build(game, content)
        if fingerprint(game_inventory(game, self.task)) != content:
            raise PreparationError(
                "Game inputs changed during preparation; retry with stable inputs"
            )
        graphics = prepare_graphics(game, built, content, self.task)
        if fingerprint(game_inventory(game, self.task)) != content:
            raise PreparationError(
                "Game inputs changed during graphics preparation; retry with stable inputs"
            )
        release = self.publish(built, system)
        directory = Path(release["directory"]).relative_to(self.root).as_posix()
        result = {
            "schema": 1,
            "directory": directory,
            "game": str(game),
            "content": content,
            "files": release["files"],
            "graphics_prepared": True,
            "graphics": graphics,
        }
        self.task.finish(result, publish=lambda: self.activate(result))
        return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--request",
        type=Path,
        required=True,
        help="UTF-8 JSON request with absolute input and tool paths",
    )
    parser.add_argument(
        "--workspace", type=Path, required=True, help="persistent preparation workspace"
    )
    args = parser.parse_args()
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")

    def notify(event):
        print(json.dumps(event, ensure_ascii=False, allow_nan=False), flush=True)

    try:
        if not WINDOWS and sys.platform != "linux":
            raise PreparationError("Full game preparation requires Windows or Linux")
        request = read_json(args.request)
        request_paths(request)
        with Task(args.workspace, notify) as task:
            Preparation(request, task).run()
        return 0
    except (Cancelled, KeyboardInterrupt):
        return 130
    except (OSError, PreparationError, ValueError) as error:
        notify({"protocol": 1, "type": "error", "message": str(error)})
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
