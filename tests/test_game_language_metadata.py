"""Check NACP language flags using synthetic control metadata."""

from pathlib import Path
import struct
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from generate_game_languages import language_mask


class LanguageMetadata(unittest.TestCase):
    def test_flags_are_not_title_presence_or_system_language_indices(self):
        data = bytearray(0x4000)
        data[:5] = b"Title"
        struct.pack_into("<I", data, 0x302C, (1 << 2) | (1 << 14))
        self.assertEqual(language_mask(data), 0x4004)

    def test_reject_invalid_metadata(self):
        for data in (b"", bytes(0x3FFF), bytes(0x4001), bytes(0x4000)):
            with self.assertRaises(ValueError):
                language_mask(data)
        data = bytearray(0x4000)
        struct.pack_into("<I", data, 0x302C, 0x10000)
        with self.assertRaises(ValueError):
            language_mask(data)


if __name__ == "__main__":
    unittest.main()
