"""Check switch discovery with handwritten A32 code and offset tables."""

from collections import Counter
from pathlib import Path
import struct
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "third_party/mhgu/tools"))
from a32_callbacks import AddressTakenFunctions
from gen import Module
from lifter import Lifter


def switch_module(middle):
    words = {
        0x00: 0xE3540001,  # cmp r4, #1
        0x04: 0x8A00000F,  # bhi default
        0x08: 0xE1A04104,  # lsl r4, r4, #2
        0x0C: 0xE28F500C,  # adr r5, table
        0x10: 0xE7944005,  # ldr r4, [r4, r5]
        0x14: middle,
        0x18: 0xE084F005,  # add pc, r4, r5
        0x20: 0x10,
        0x24: 0x18,
        0x30: 0xE3A00001,
        0x34: 0xE12FFF1E,
        0x38: 0xE3A00002,
        0x3C: 0xE12FFF1E,
        0x48: 0xE3A00003,
        0x4C: 0xE12FFF1E,
    }
    image = bytearray(0x50)
    for offset, value in words.items():
        struct.pack_into("<I", image, offset, value)
    module = Module.__new__(Module)
    module.name, module.base, module.lo, module.hi = "synthetic", 0x1000, 0x1000, 0x1050
    module.words = struct.unpack("<20I", image)
    module.addresses = AddressTakenFunctions(image, module.base, module.lo, module.hi)
    module.lifter = Lifter(image, module.base, module.lo, module.hi)
    module.cache, module.data = {}, set()
    module.stats, module.unsupported, module.undetected = Counter(), Counter(), []
    module.entry_set = {module.lo}
    return module


class JumpTableTests(unittest.TestCase):
    def test_scheduled_simd_arithmetic_keeps_both_cases_local(self):
        for instruction in (0xF2044F06, 0xF2244F06):  # vmax/vmin.f32 d4, d4, d6
            with self.subTest(instruction=hex(instruction)):
                module = switch_module(instruction)
                code, labels, external, tables = module.scan(module.lo, module.hi)
                self.assertEqual(tables[0x1018], (0x1020, [0x1030, 0x1038], 2))
                self.assertTrue({0x1030, 0x1038, 0x1048} <= code & labels)
                self.assertFalse({0x1020, 0x1024} & code)
                self.assertEqual(external, set())
                self.assertEqual(module.undetected, [])
                source = "\n".join(
                    module.emit_function(module.lo, module.hi, code, labels, tables, {}, set())
                )
                self.assertIn("goto L_1030", source)
                self.assertIn("goto L_1038", source)

    def test_actual_core_writes_and_control_flow_still_reject_the_table(self):
        for instruction in (0xE3A04000, 0xEE104A10, 0xF425070D, 0xFA000000, 0xFFFFFFFF):
            with self.subTest(instruction=hex(instruction)):
                module = switch_module(instruction)
                self.assertIsNone(module.jump_table(0x1018, module.lo, module.hi))

    def test_unrelated_core_and_vector_loads_preserve_the_table(self):
        for instruction in (0xE3A06000, 0xED9F4B10, 0xF426070F):
            with self.subTest(instruction=hex(instruction)):
                module = switch_module(instruction)
                self.assertEqual(
                    module.jump_table(0x1018, module.lo, module.hi), (0x1020, [0x1030, 0x1038], 2)
                )

    def test_link_register_writeback_is_not_a_vector_destination(self):
        module = switch_module(0xF42E070D)  # vld1.8 {d0}, [lr]!
        words = list(module.words)
        words[3], words[4], words[6] = 0xE28FE00C, 0xE794400E, 0xE084F00E
        module.words = tuple(words)
        self.assertIsNone(module.jump_table(0x1018, module.lo, module.hi))


if __name__ == "__main__":
    unittest.main()
