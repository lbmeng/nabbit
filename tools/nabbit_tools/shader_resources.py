"""Read NVN programs from bounded BNSH and BAHS resource containers."""

from dataclasses import dataclass
import struct

from .nso import FormatError

BNSH_STAGES = (0, 3, 4, 2, 1, 5)
SPH_STAGES = {1: 0, 2: 3, 3: 4, 4: 2, 5: 1}
BAHS_STAGES = (0, 1, 2, 5)


class Reader:
    def __init__(self, data):
        self.data = memoryview(data)

    def span(self, offset, size):
        if offset < 0 or size < 0 or offset > len(self.data) or size > len(self.data) - offset:
            raise FormatError("shader resource range is outside its container")
        return self.data[offset : offset + size]

    def number(self, offset, fmt="I"):
        return struct.unpack("<" + fmt, self.span(offset, struct.calcsize("<" + fmt)))[0]


@dataclass(frozen=True)
class Shader:
    stage: int
    code: bytes
    constant_offset: int
    constant_size: int
    local_size: tuple[int, int, int] = (1, 1, 1)
    shared_memory: int = 0


def shader_from_control(reader, stage, control, control_size, code, code_size):
    metadata = Reader(reader.span(control, control_size))
    if control_size < 0x704 or metadata.number(0) != 0x98761234:
        raise FormatError("unsupported NVN shader control section")
    constant_size, constant_offset = metadata.number(0x6FC), metadata.number(0x700)
    if (
        not code_size
        or code_size > 16 * 1024 * 1024
        or not constant_offset
        or constant_offset > code_size
        or constant_size > code_size - constant_offset
    ):
        raise FormatError("NVN shader constants are outside the code area")
    payload = bytes(reader.span(code, code_size))
    if stage != 5:
        if len(payload) < 0x80 or payload[:4] != b"\x78\x56\x34\x12":
            raise FormatError("graphics shader is missing its NVN header")
        actual = SPH_STAGES.get((struct.unpack_from("<I", payload, 0x30)[0] >> 10) & 15)
        if actual != stage or constant_offset < 0x80:
            raise FormatError("graphics shader stage disagrees with its descriptor")
    elif payload[:4] == b"\x78\x56\x34\x12":
        raise FormatError("compute descriptor points at a graphics shader")
    local = (
        tuple(metadata.number(0x748 + i * 4) or 1 for i in range(3)) if stage == 5 else (1, 1, 1)
    )
    if any(value > 1024 for value in local) or local[0] * local[1] * local[2] > 1024:
        raise FormatError("unsupported compute workgroup size")
    shared = metadata.number(0x754) if stage == 5 else 0
    if shared > 65536 or shared % 4:
        raise FormatError("unsupported compute shared memory size")
    return Shader(stage, payload, constant_offset, constant_size, local, shared)


def bnsh_programs(data):
    reader = Reader(data)
    if (
        reader.span(0, 8) != b"BNSH\0\0\0\0"
        or reader.span(0xC, 2) != b"\xff\xfe"
        or reader.span(0x60, 4) != b"grsc"
    ):
        raise FormatError("unsupported BNSH header")
    size = reader.number(0x1C)
    reader = Reader(reader.span(0, size))
    count, table = reader.number(0x7C), reader.number(0x80, "Q")
    if not count or count > 65536 or table < 0x88:
        raise FormatError("invalid BNSH variation table")
    reader.span(table, count * 0x40)
    stages = {}
    for index in range(count):
        address = reader.number(table + index * 0x40 + 0x10, "Q")
        if not address:
            raise FormatError("BNSH variation has no binary program")
        reader.span(address, 0x38)
        program = [None] * 6
        for slot, stage in enumerate(BNSH_STAGES):
            descriptor = reader.number(address + 8 + slot * 8, "Q")
            if not descriptor:
                continue
            if (descriptor, stage) not in stages:
                control, code = (
                    reader.number(descriptor + 8, "Q"),
                    reader.number(descriptor + 16, "Q"),
                )
                code_size, control_size = (
                    reader.number(descriptor + 24),
                    reader.number(descriptor + 28),
                )
                stages[descriptor, stage] = shader_from_control(
                    reader, stage, control, control_size, code, code_size
                )
            program[stage] = stages[descriptor, stage]
        if not any(program) or (program[5] and any(program[:5])):
            raise FormatError("invalid BNSH program stage combination")
        yield tuple(program)


def _bahs_array(reader, base, boundary):
    length, count = reader.number(base), reader.number(base + 4)
    if not count or count > 65536 or length < 8 or length > boundary - base:
        raise FormatError("invalid BAHS array")
    entries, position = [], base + 8
    for _ in range(count):
        size = reader.number(position)
        if size < 16 or size > base + length - position:
            raise FormatError("invalid BAHS array entry")
        entries.append((position, size))
        position += size
    if position != base + length:
        raise FormatError("BAHS array size mismatch")
    return entries, position


def bahs_programs(data):
    reader = Reader(data)
    if reader.span(0, 4) != b"BAHS" or reader.number(4) != 9 or reader.number(8) != len(data):
        raise FormatError("unsupported BAHS archive")
    code_size, code_base = reader.number(0x18), reader.number(0x1C)
    reader.span(code_base, code_size)
    if not code_size or not 0x20 <= code_base <= 16 * 1024 * 1024:
        raise FormatError("invalid BAHS code region")
    # Find an entire bounded array, not individual byte patterns inside controls
    arrays = []
    for base in range(0x20, code_base - 40, 4):
        length, count = reader.number(base), reader.number(base + 4)
        if not 1 <= count <= 65536 or not 40 <= length <= code_base - base:
            continue
        entry = base + 24
        size, relative = reader.number(entry + 8), reader.number(entry + 12, "i")
        control = entry + relative
        if not 0x704 <= size <= 0x10000 or not 0 <= control <= code_base - size:
            continue
        if reader.span(control, 4) != b"\x34\x12\x76\x98":
            continue
        try:
            binaries, end = _bahs_array(reader, base, code_base)
            programs, _ = _bahs_array(reader, end, code_base)
        except FormatError:
            continue
        arrays.append((binaries, programs))
    if len(arrays) != 1:
        raise FormatError("BAHS binary/program arrays are missing or ambiguous")
    binaries, programs = arrays[0]
    shaders = []
    for position, length in binaries:
        if length < 32:
            raise FormatError("truncated BAHS binary descriptor")
        entry = position + 16
        code_offset, reserved = reader.number(entry), reader.number(entry + 4)
        control_size, relative = reader.number(entry + 8), reader.number(entry + 12, "i")
        control = entry + relative
        if reserved or code_offset % 0x100 or control < 0 or control_size > code_base - control:
            raise FormatError("invalid BAHS binary descriptor")
        constant_size, constant_offset = (
            reader.number(control + 0x6FC),
            reader.number(control + 0x700),
        )
        size = constant_offset + constant_size
        if code_offset > code_size or size > code_size - code_offset:
            raise FormatError("BAHS shader exceeds its code region")
        code = code_base + code_offset
        header = reader.span(code, min(size, 0x34))
        stage = (
            SPH_STAGES.get((reader.number(code + 0x30) >> 10) & 15)
            if header[:4] == b"\x78\x56\x34\x12"
            else 5
        )
        if stage is None:
            raise FormatError("invalid BAHS shader stage")
        shaders.append(shader_from_control(reader, stage, control, control_size, code, size))
    for index, (position, length) in enumerate(programs):
        name_size, mask, first = (reader.number(position + offset) for offset in (4, 8, 12))
        if not 0 < name_size <= length - 16 or not 0 < mask < 16 or (mask & 8 and mask != 8):
            raise FormatError("invalid BAHS program descriptor")
        last = (
            reader.number(programs[index + 1][0] + 12)
            if index + 1 < len(programs)
            else len(shaders)
        )
        stage_order = [stage for bit, stage in enumerate(BAHS_STAGES) if mask & (1 << bit)]
        if (
            first >= last
            or last > len(shaders)
            or (last - first) % len(stage_order)
            or (index == 0 and first != 0)
        ):
            raise FormatError("BAHS program references an invalid binary range")
        for variation in range(first, last, len(stage_order)):
            program = [None] * 6
            for offset, stage in enumerate(stage_order):
                shader = shaders[variation + offset]
                if shader.stage != stage:
                    raise FormatError("BAHS binary order disagrees with its program")
                program[stage] = shader
            yield tuple(program)
