"""Reject invalid A32 doubleword operands before emitting native C."""

from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(sys.argv.pop(1)).resolve() / "tools"))
from lifter import Lifter, Unsupported


class RegisterPairTests(unittest.TestCase):
    def test_all_doubleword_register_pairs(self):
        lifter = Lifter(bytes(256), 0x1000, 0x1000, 0x1100)
        for encoding, shift in (
            (0xE1C200D0, 12),
            (0xE1C200F0, 12),
            (0xE1B20F9F, 12),
            (0xE1A24F90, 0),
        ):
            for register in range(16):
                with self.subTest(encoding=hex(encoding), register=register):
                    word = encoding | register << shift
                    if register & 1 or register >= 14:
                        with self.assertRaises(Unsupported):
                            lifter.lift(word, 0x1000)
                    else:
                        code = lifter.lift(word, 0x1000).code
                        self.assertIn(f"c->r[{register + 1}]", code)
                        self.assertNotIn("c->r[16]", code)


if __name__ == "__main__":
    unittest.main()
