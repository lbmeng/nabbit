import struct
import unittest

from nabbit_tools.nso import FormatError
from nabbit_tools.shader_resources import bahs_programs, bnsh_programs


def control(size=0x100):
    data = bytearray(0x780)
    struct.pack_into("<I", data, 0, 0x98761234)
    struct.pack_into("<I", data, 0x700, size)
    return data


def code(stage):
    data = bytearray(0x100)
    if stage != 5:
        struct.pack_into("<I", data, 0, 0x12345678)
        struct.pack_into("<I", data, 0x30, {0: 1, 1: 5, 2: 4, 3: 2, 4: 3}[stage] << 10)
    return data


def bnsh(stage=0):
    data = bytearray(0x1000)
    data[:8] = b"BNSH\0\0\0\0"
    data[0xC:0xE] = b"\xff\xfe"
    data[0x60:0x64] = b"grsc"
    struct.pack_into("<I", data, 0x1C, len(data))
    struct.pack_into("<IQ", data, 0x7C, 1, 0xC0)
    struct.pack_into("<Q", data, 0xD0, 0x100)
    slot = (0, 4, 3, 1, 2, 5)[stage]
    struct.pack_into("<Q", data, 0x108 + slot * 8, 0x180)
    struct.pack_into("<QQII", data, 0x188, 0x200, 0xC00, 0x100, 0x780)
    data[0x200:0x980] = control()
    data[0xC00:0xD00] = code(stage)
    return data


def bahs(last_stage=0):
    # Three entries share one vertex control, with two separately paired programs
    data = bytearray(0x3000)
    data[:4] = b"BAHS"
    struct.pack_into("<II", data, 4, 9, len(data))
    struct.pack_into("<II", data, 0x18, 0x1000, 0x2000)
    base, stride = 0x100, 0x800
    struct.pack_into("<II", data, base, 8 + 2 * stride + 64, 3)
    for index, stage in enumerate((0, 1, last_stage)):
        position = base + 8 + index * stride
        length = stride if index < 2 else 64
        struct.pack_into("<I", data, position, length)
        ctrl = position + 0x60 if index < 2 else base + 8 + 0x60
        struct.pack_into(
            "<IIIi", data, position + 16, index * 0x100, 0, 0x780, ctrl - (position + 16)
        )
        data[ctrl : ctrl + 0x780] = control()
        data[0x2000 + index * 0x100 : 0x2100 + index * 0x100] = code(stage)
    p = base + 8 + 2 * stride + 64
    struct.pack_into("<II", data, p, 48, 2)
    struct.pack_into("<4I", data, p + 8, 20, 4, 3, 0)
    data[p + 24 : p + 28] = b"one\0"
    struct.pack_into("<4I", data, p + 28, 20, 4, 8 if last_stage == 5 else 1, 2)
    data[p + 44 : p + 48] = b"two\0"
    return data


class ShaderResourcesTests(unittest.TestCase):
    def test_all_bnsh_stage_slots(self):
        for stage in range(6):
            (program,) = bnsh_programs(bnsh(stage))
            self.assertEqual(program[stage].code, code(stage))
            self.assertEqual(program[stage].constant_offset, 0x100)
            self.assertEqual(sum(s is not None for s in program), 1)

    def test_bnsh_ranges_and_stage_mismatch(self):
        for offset, fmt, value in (
            (0x1C, "I", 0x60),
            (0x7C, "I", 0x10001),
            (0x80, "Q", 0xFFF),
            (0xD0, "Q", 0),
            (0x188, "Q", 0xFFF),
            (0x198, "I", 0x10000001),
            (0x900, "I", 0x101),
            (0xC30, "I", 5 << 10),
        ):
            data = bnsh()
            struct.pack_into("<" + fmt, data, offset, value)
            with self.subTest(offset=offset), self.assertRaises(FormatError):
                list(bnsh_programs(data))

    def test_bnsh_truncation(self):
        data = bnsh()
        for size in (0, 8, 0x80, 0xFF, 0x8FF, 0xC80, len(data) - 1):
            with self.subTest(size=size), self.assertRaises(FormatError):
                list(bnsh_programs(data[:size]))

    def test_bahs_shared_controls_and_program_pairing(self):
        first, second = bahs_programs(bahs())
        self.assertEqual(first[0], second[0])
        self.assertEqual(first[1].stage, 1)
        self.assertIsNone(second[1])

    def test_bahs_compute_uses_bit_three(self):
        first, second = bahs_programs(bahs(last_stage=5))
        self.assertEqual(first[0].stage, 0)
        self.assertEqual(second[5].stage, 5)
        self.assertEqual(second[5].local_size, (1, 1, 1))
        self.assertIsNone(second[3])

    def test_compute_shared_memory_metadata(self):
        data = bnsh(5)
        struct.pack_into("<I", data, 0x954, 2312)
        (program,) = bnsh_programs(data)
        self.assertEqual(program[5].shared_memory, 2312)
        for invalid in (1, 65540):
            struct.pack_into("<I", data, 0x954, invalid)
            with self.assertRaises(FormatError):
                list(bnsh_programs(data))

    def test_bahs_rejects_wrong_ranges_and_pairing(self):
        for offset, value in (
            (4, 10),
            (8, 1),
            (0x18, 0x10000),
            (0x100, 9),
            (0x104, 4),
            (0x118, 0x10000),
            (0x124, 0x7FFFFFFF),
            (0x900 + 8 + 16, 0),
            (0x1164, 2),
        ):
            data = bahs()
            struct.pack_into("<I", data, offset, value)
            with self.subTest(offset=offset), self.assertRaises(FormatError):
                list(bahs_programs(data))


if __name__ == "__main__":
    unittest.main()
