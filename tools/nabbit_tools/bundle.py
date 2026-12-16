"""Read and validate self-contained launcher packages."""

from pathlib import Path, PurePosixPath
import re

from .i18n import tr
from .preparation import file_digest, read_json
from .process import PreparationError


LAUNCHER = "NabbitLauncher.exe"
PATHS = {
    "python": "runtime/python/python.exe",
    "pythonw": "runtime/python/pythonw.exe",
    "cmake": "runtime/cmake/bin/cmake.exe",
    "ninja": "runtime/ninja.exe",
    "nstool": "runtime/nstool.exe",
    "settings": "runtime/nabbit-config.dll",
    "worker": "source/tools/prepare_game.py",
    "launcher": "source/tools/launcher.py",
    "toolchain": "runtime/toolchain",
    "graphics_sdk": "runtime/graphics-sdk",
    "source_root": "source",
}


def relative_path(root, name):
    if not isinstance(name, str) or not name or len(name) > 4096:
        raise PreparationError(tr("invalid_package_path"))
    path = PurePosixPath(name)
    if (
        path.is_absolute()
        or path.as_posix() != name
        or ".." in path.parts
        or "\\" in name
        or ":" in name
        or any(ord(character) < 32 for character in name)
    ):
        raise PreparationError(tr("package_escape"))
    result = Path(root) / name
    if result.resolve() != result:
        raise PreparationError(tr("package_link"))
    return result


class Bundle:
    def __init__(self, root):
        self.root = Path(root).resolve()
        try:
            self.manifest = read_json(self.root / "bundle.json", 32 * 1024 * 1024)
        except (OSError, PreparationError) as error:
            raise PreparationError(tr("unreadable_manifest")) from error
        manifest = self.manifest
        if (
            not isinstance(manifest, dict)
            or type(manifest.get("schema")) is not int
            or manifest["schema"] != 1
            or not isinstance(manifest.get("files"), dict)
            or not 1 <= len(manifest["files"]) <= 100000
            or not isinstance(manifest.get("version"), str)
            or len(manifest["version"]) > 64
            or manifest.get("paths") != PATHS
        ):
            raise PreparationError(tr("unsupported_manifest"))
        self.paths = {name: relative_path(self.root, path) for name, path in PATHS.items()}
        required = {
            value
            for key, value in PATHS.items()
            if key not in {"toolchain", "graphics_sdk", "source_root"}
        }
        required.update(
            (
                LAUNCHER,
                "runtime/toolchain/bin/x86_64-w64-mingw32-clang.exe",
                "runtime/graphics-sdk/graphics-sdk.json",
                "source/CMakeLists.txt",
            )
        )
        if not required <= manifest["files"].keys():
            raise PreparationError(tr("missing_inputs"))
        for name, expected in manifest["files"].items():
            relative_path(self.root, name)
            if (
                not isinstance(expected, dict)
                or type(expected.get("size")) is not int
                or expected["size"] < 0
                or not re.fullmatch(r"[0-9a-f]{64}", str(expected.get("sha256", "")))
            ):
                raise PreparationError(tr("invalid_inventory"))

    def verify_file(self, name, check=lambda: None):
        expected = self.manifest["files"].get(name)
        path = relative_path(self.root, name)
        if (
            expected is None
            or not path.is_file()
            or path.stat().st_size != expected["size"]
            or file_digest(path, check) != expected["sha256"]
        ):
            raise PreparationError(tr("damaged_file", name=name))
        return path

    def verify(self, check=lambda: None, progress=lambda completed, total: None):
        from prepare_game import tree_files

        files = self.manifest["files"]
        actual = {path.relative_to(self.root).as_posix() for path in tree_files(self.root)}
        if actual != set(files) | {"bundle.json"}:
            raise PreparationError(tr("unexpected_files"))
        for index, name in enumerate(files, 1):
            check()
            self.verify_file(name, check)
            if index % 64 == 0 or index == len(files):
                progress(index, len(files))

    def request(self, *, game=None, source=None, update=None, keys=None, firmware=None, jobs=8):
        result = {"schema": 1, "jobs": jobs}
        result.update(
            {
                name: str(self.paths[name])
                for name in ("cmake", "ninja", "toolchain", "graphics_sdk")
            }
        )
        if game:
            if source or update or (keys and not firmware):
                raise PreparationError(tr("imported_options"))
            result["game"] = str(Path(game).resolve())
        else:
            if not source or not keys:
                raise PreparationError(tr("select_package"))
            result.update(
                source=str(Path(source).resolve()),
                keys=str(Path(keys).resolve()),
                nstool=str(self.paths["nstool"]),
            )
            if update:
                result["update"] = str(Path(update).resolve())
        if firmware:
            if not keys:
                raise PreparationError(tr("firmware_keys"))
            result.update(
                firmware=str(Path(firmware).resolve()),
                keys=str(Path(keys).resolve()),
                nstool=str(self.paths["nstool"]),
            )
        return result
