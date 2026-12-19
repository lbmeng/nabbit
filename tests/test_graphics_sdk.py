"""Check SDK relocation, identity and input integrity without game data."""

from pathlib import Path
import shutil
import tempfile
import unittest

from nabbit_tools.graphics_sdk import (
    ABI,
    HOST,
    REQUIRED,
    SOURCE_FILES,
    source_identity,
    verify_sdk,
    write_manifest,
)
from nabbit_tools.preparation import atomic_json, file_digest, read_json
from nabbit_tools.process import PreparationError


class GraphicsSdkTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(prefix="nabbit-sdk-")
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name).resolve()
        self.sdk = self.root / "sdk"
        self.source = self.root / "source"
        (self.source / "cmake").mkdir(parents=True)
        for name in SOURCE_FILES[HOST]:
            (self.source / "cmake" / name).write_text(
                "# Pinned synthetic input\n", encoding="utf-8"
            )
        self.compiler = self.root / "compiler.exe"
        self.compiler.write_bytes(b"synthetic compiler")
        files = {}
        for name in REQUIRED[HOST]:
            path = self.sdk / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b"synthetic SDK file")
            files[name] = {"size": path.stat().st_size, "sha256": file_digest(path)}
        self.manifest = {
            "schema": 1,
            "abi": ABI[HOST],
            "source": source_identity(self.source),
            "compiler_sha256": file_digest(self.compiler),
            "files": files,
        }
        atomic_json(self.sdk / "graphics-sdk.json", self.manifest)

    def verify(self):
        return verify_sdk(self.sdk, self.source, self.compiler)

    def test_relocation_preserves_identity(self):
        identity = self.verify()
        moved = self.root / "新 SDK 路径"
        shutil.copytree(self.sdk, moved)
        self.assertEqual(verify_sdk(moved, self.source, self.compiler), identity)

    def test_incompatible_abi_is_rejected(self):
        atomic_json(self.sdk / "graphics-sdk.json", dict(self.manifest, abi="another-abi"))
        with self.assertRaisesRegex(PreparationError, "match"):
            self.verify()

    def test_cross_build_checks_target_instead_of_python_host(self):
        target = "Windows" if HOST == "Linux" else "Linux"
        other = self.root / "cross"
        for name in REQUIRED[target]:
            path = other / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b"foreign SDK input")
        for name in SOURCE_FILES[target]:
            (self.source / "cmake" / name).write_text("# Target input\n", encoding="utf-8")
        identity = write_manifest(other, self.source, self.compiler, target=target)
        self.assertEqual(verify_sdk(other, self.source, self.compiler, target=target), identity)
        with self.assertRaisesRegex(PreparationError, "match"):
            verify_sdk(other, self.source, self.compiler)
        with self.assertRaisesRegex(PreparationError, "match"):
            verify_sdk(self.sdk, self.source, self.compiler, target=target)

    def test_modified_and_missing_libraries_are_rejected(self):
        path = self.sdk / next(name for name in REQUIRED[HOST] if name.startswith("lib/libSDL3."))
        path.write_bytes(b"damaged")
        with self.assertRaisesRegex(PreparationError, "damaged"):
            self.verify()
        path.unlink()
        with self.assertRaisesRegex(PreparationError, "missing"):
            self.verify()

    def test_compiler_and_source_changes_invalidate_sdk(self):
        self.compiler.write_bytes(b"new compiler")
        with self.assertRaisesRegex(PreparationError, "compiler"):
            self.verify()
        self.compiler.write_bytes(b"synthetic compiler")
        (self.source / "cmake" / SOURCE_FILES[HOST][0]).write_bytes(b"changed pins")
        with self.assertRaisesRegex(PreparationError, "pinned dependencies"):
            self.verify()

    def test_extra_cmake_input_and_escaping_inventory_are_rejected(self):
        extra = self.sdk / "lib/unlisted.cmake"
        extra.write_text("# Unexpected build input\n", encoding="utf-8")
        with self.assertRaisesRegex(PreparationError, "unexpected"):
            self.verify()
        extra.unlink()
        for name in ("../outside", "/outside", "C:/outside", "lib/../outside", "lib\\outside"):
            changed = read_json(self.sdk / "graphics-sdk.json")
            changed["files"][name] = {"size": 0, "sha256": "0" * 64}
            atomic_json(self.sdk / "graphics-sdk.json", changed)
            with self.assertRaisesRegex(PreparationError, "inventory"):
                self.verify()
            atomic_json(self.sdk / "graphics-sdk.json", self.manifest)


if __name__ == "__main__":
    unittest.main()
