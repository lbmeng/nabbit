import struct
import sys
from pathlib import Path
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "third_party" / "mhgu" / "tools"))
from a32_callbacks import AddressTakenFunctions


class CallbackTests(unittest.TestCase):
    def finder(self, words):
        image = bytearray(0x100)
        for offset, word in words.items():
            struct.pack_into("<I", image, offset, word)
        return AddressTakenFunctions(image, 0x1000, 0x1000, 0x1100)

    def test_literal_across_unrelated_register_write(self):
        finder = self.finder(
            {0: 0xE59F1008, 4: 0xE3A00001, 8: 0xE08F1001, 16: 0x30, 0x40: 0xE12FFF1E}
        )
        self.assertEqual(finder.target(0x1008, 0x1000), 0x1040)

    def test_negative_offset(self):
        finder = self.finder(
            {
                0x80: 0xE59F1008,
                0x84: 0xE3A00001,
                0x88: 0xE08F1001,
                0x90: 0xFFFFFFB0,
                0x40: 0xE12FFF1E,
            }
        )
        self.assertEqual(finder.target(0x1088, 0x1080), 0x1040)

    def test_overwrite_condition_and_branch_barriers(self):
        for middle in (0xE3A01001, 0x13A01001, 0xEA000000, 0xE12FFF1E):
            finder = self.finder({0: 0xE59F1008, 4: middle, 8: 0xE08F1001, 16: 0x30})
            self.assertIsNone(finder.target(0x1008, 0x1000))

    def test_conditional_literal_is_not_a_constant(self):
        finder = self.finder({0: 0x159F1008, 4: 0xE3A00001, 8: 0xE08F1001, 16: 0x30})
        self.assertIsNone(finder.target(0x1008, 0x1000))

    def test_adr_and_bounds(self):
        for word, expected in (
            (0xE28F0020, 0x1028),
            (0xE24F0008, 0x1000),
            (0xE24F0010, None),
            (0xE28F0001, None),
            (0xE28F0C01, None),
        ):
            self.assertEqual(
                self.finder({0: word, 0x28: 0xE12FFF1E}).target(0x1000, 0x1000), expected
            )

    def test_text_float_constants_are_not_function_boundaries(self):
        finder = self.finder({0: 0xE28F0020, 0x28: 0x3F800000})
        self.assertIsNone(finder.target(0x1000, 0x1000))


if __name__ == "__main__":
    unittest.main()
