"""Discover A32 text addresses formed by PC-relative address arithmetic."""

import struct

from capstone import Cs, CS_ARCH_ARM, CS_MODE_ARM
from capstone.arm import ARM_REG_PC, ARM_REG_R0


class AddressTakenFunctions:
    def __init__(self, image, base, text_start, text_end):
        self.image, self.base = image, base
        self.start, self.end = text_start, text_end
        self.decoder = Cs(CS_ARCH_ARM, CS_MODE_ARM)
        self.decoder.detail = True

    def word(self, address):
        offset = address - self.base
        if offset < 0 or offset + 4 > len(self.image):
            return None
        return struct.unpack_from("<I", self.image, offset)[0]

    def literal_register(self, address, entry, register):
        if register > 12:
            return None
        for previous in range(address - 4, max(entry - 4, address - 68), -4):
            word = self.word(previous)
            if word is None or word & 0x0e000000 == 0x0a000000:
                return None
            instruction = next(self.decoder.disasm(struct.pack("<I", word), previous), None)
            if instruction is None:
                return None
            written = instruction.regs_access()[1]
            if ARM_REG_PC in written:
                return None
            if ARM_REG_R0 + register not in written:
                continue
            if word & 0xff7f0000 != 0xe51f0000:
                return None
            offset = word & 0xfff
            return self.word(previous + 8 + (offset if word & 0x800000 else -offset))
        return None

    def target(self, address, entry):
        word = self.word(address)
        if word is None:
            return None
        if word & 0xffff0000 in (0xe28f0000, 0xe24f0000):
            rotation, value = ((word >> 8) & 15) * 2, word & 255
            value = ((value >> rotation) | (value << (32 - rotation))) & 0xffffffff if rotation else value
            delta = value if word & 0x00400000 == 0 else -value
        elif word & 0xffff0ff0 == 0xe08f0000:
            delta = self.literal_register(address, entry, word & 15)
            if delta is None:
                return None
        else:
            return None
        result = (address + 8 + delta) & 0xffffffff
        if not self.start <= result < self.end or result & 3:
            return None
        first = self.word(result)
        # A callback cannot depend on condition flags left by an arbitrary caller
        # This also excludes common text-resident float constants and offset tables
        if first is None or first >> 28 not in (14, 15):
            return None
        instruction = next(self.decoder.disasm(struct.pack("<I", first), result), None)
        return result if instruction is not None else None
