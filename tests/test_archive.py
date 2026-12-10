import struct
import unittest

from nabbit_tools.archive import decode_yaz0, sarc_members
from nabbit_tools.nso import FormatError


def yaz0(size, payload):
    return b"Yaz0" + struct.pack(">I", size) + bytes(8) + payload


def sarc(endian="<", name=b"dir/resource\0", payload=b"sample"):
    names = name + bytes(-len(name) % 4)
    base = 20 + 12 + 16 + 8 + len(names)
    return (
        b"SARC"
        + struct.pack(endian + "HHIIHH", 20, 0xFEFF, base + len(payload), base, 0x100, 0)
        + b"SFAT"
        + struct.pack(endian + "HHI", 12, 1, 101)
        + struct.pack(endian + "4I", 0, 0x1000000, 0, len(payload))
        + b"SFNT"
        + struct.pack(endian + "HH", 8, 0)
        + names
        + payload
    )


class ArchiveTests(unittest.TestCase):
    def test_literals_and_overlapping_matches(self):
        self.assertEqual(decode_yaz0(yaz0(9, b"\xe0abc\x40\x02")), b"abcabcabc")
        self.assertEqual(decode_yaz0(yaz0(274, b"\x80a\0\0\xff")), b"a" * 274)
        self.assertEqual(decode_yaz0(yaz0(0, b"")), b"")

    def test_yaz0_limits_and_truncation(self):
        encoded = yaz0(9, b"\xe0abc\x40\x02")
        for count in range(len(encoded)):
            with self.subTest(count=count), self.assertRaises(FormatError):
                decode_yaz0(encoded[:count])
        for encoded in (yaz0(2, b"\0\x10\0"), yaz0(2, b"\x80a\x10\0"), yaz0(20, b"\x80a\0\0")):
            with self.assertRaises(FormatError):
                decode_yaz0(encoded)
        with self.assertRaises(FormatError):
            decode_yaz0(yaz0(100, b""), limit=99)

    def test_yaz0_cancellation(self):
        def cancel():
            raise InterruptedError("cancelled")

        with self.assertRaises(InterruptedError):
            decode_yaz0(yaz0(1, b"\x80x"), check=cancel)

    def test_both_sarc_byte_orders(self):
        for endian in ("<", ">"):
            name, data = list(sarc_members(sarc(endian)))[0]
            self.assertEqual(name, "dir/resource")
            self.assertEqual(data, b"sample")
            self.assertTrue(data.readonly)

    def test_sarc_bounds_and_names(self):
        encoded = sarc()
        for count in range(len(encoded)):
            with self.subTest(count=count), self.assertRaises(FormatError):
                list(sarc_members(encoded[:count]))
        for offset, value in ((6, 0), (12, 32), (38, 255), (47, 255), (51, 255)):
            damaged = bytearray(encoded)
            damaged[offset] = value
            with self.subTest(offset=offset), self.assertRaises(FormatError):
                list(sarc_members(damaged))
        with self.assertRaises(FormatError):
            list(sarc_members(sarc(name=b"\xff\0")))
        with self.assertRaises(FormatError):
            list(sarc_members(sarc(name=b"abcd")))

    def test_archive_names_are_not_extracted(self):
        name, data = list(sarc_members(sarc(name=b"../../outside\0")))[0]
        self.assertEqual(name, "../../outside")
        self.assertEqual(data, b"sample")


if __name__ == "__main__":
    unittest.main()
