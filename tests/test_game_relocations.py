"""Exercise dynamic ARM relocations without a game module or backend download."""

from pathlib import Path
import struct
import sys
from types import SimpleNamespace
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from recompile_game import apply_relocations
from nabbit_tools.nso import FormatError


def fixture(kind, binding=1, section=0, explicit=False, addend=12):
    image = bytearray(64)
    struct.pack_into("<IIi", image, 0, 32, kind | 1 << 8, addend)
    struct.pack_into("<i", image, 32, 0x12345678 if explicit else addend)
    module = SimpleNamespace(
        image=image, syms=[("", 0, 0, 0, 0), ("symbol", binding << 4, section, 0x200, 4)]
    )
    metadata = {
        "relocations": [{"encoding": "RELA" if explicit else "REL", "address": 0, "count": 1}]
    }
    return module, metadata


class Relocations(unittest.TestCase):
    def relocate(self, kind, expected, symbols=None, **options):
        module, metadata = fixture(kind, **options)
        before = bytes(module.image)
        image = apply_relocations(module, metadata, 0x1000, symbols or {})
        self.assertEqual(struct.unpack_from("<I", image, 32)[0], expected)
        self.assertEqual(bytes(module.image), before)

    def test_import_and_local_addends(self):
        for kind in (2, 21):
            self.relocate(kind, 0x300C, {"symbol": (0x3000, 1)})
            self.relocate(kind, 0x120C, section=1)
            self.relocate(kind, 0x20C, section=0xFFF1)

    def test_jump_slot_implicit_and_explicit_addends(self):
        self.relocate(22, 0x3000, {"symbol": (0x3000, 1)}, addend=0x12345678)
        self.relocate(22, 0x2FF4, {"symbol": (0x3000, 1)}, explicit=True, addend=-12)

    def test_undefined_weak_and_wrapping(self):
        self.relocate(2, 12, binding=2)
        self.relocate(21, 4, {"symbol": (0xFFFFFFF8, 1)})

    def test_relative_and_none(self):
        module, metadata = fixture(23)
        struct.pack_into("<I", module.image, 4, 23)
        image = apply_relocations(module, metadata, 0x1000, {})
        self.assertEqual(struct.unpack_from("<I", image, 32)[0], 0x100C)
        struct.pack_into("<II", module.image, 0, 0xFFFFFFFF, 0)
        self.assertEqual(apply_relocations(module, metadata, 0x1000, {}), bytes(module.image))

    def test_rejects_missing_and_unhandled_relocations(self):
        for kind, options in ((2, {}), (20, {}), (23, {}), (2, {"section": 0xFFF2})):
            with self.subTest(kind=kind, options=options):
                module, metadata = fixture(kind, **options)
                with self.assertRaises(FormatError):
                    apply_relocations(module, metadata, 0x1000, {})


if __name__ == "__main__":
    unittest.main()
