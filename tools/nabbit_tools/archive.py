"""Bounded readers for the game's Yaz0-compressed SARC resource archives."""

import ctypes
import hashlib
from pathlib import Path
import struct

from .nso import FormatError

RESOURCE_LIMIT = 256 * 1024 * 1024
_native_decoder = None
_decoder_identity = "python"


def use_yaz0_library(path):
    global _native_decoder, _decoder_identity
    path = Path(path).resolve(strict=True)
    library = ctypes.CDLL(str(path))
    decode = library.nabbit_decode_yaz0
    decode.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_void_p, ctypes.c_size_t]
    decode.restype = ctypes.c_int
    _native_decoder = library, decode
    _decoder_identity = hashlib.sha256(path.read_bytes()).hexdigest()


def decoder_identity():
    return _decoder_identity


def decode_yaz0(data, limit=RESOURCE_LIMIT, check=lambda: None):
    if len(data) < 16 or data[:4] != b"Yaz0":
        raise FormatError("missing Yaz0 header")
    size = int.from_bytes(data[4:8], "big")
    if size > min(limit, RESOURCE_LIMIT):
        raise FormatError("Yaz0 output exceeds the resource limit")
    if _native_decoder is not None:
        check()
        output = ctypes.create_string_buffer(size)
        encoded = ctypes.c_char_p(bytes(data))
        if not _native_decoder[1](encoded, len(data), output, size):
            raise FormatError("invalid Yaz0 payload")
        check()
        return output.raw
    output = bytearray()
    position, blocks = 16, 0
    while len(output) < size:
        if not blocks % 1024:
            check()
        blocks += 1
        if position >= len(data):
            raise FormatError("truncated Yaz0 flags")
        flags = data[position]
        position += 1
        for bit in range(7, -1, -1):
            if len(output) == size:
                break
            if flags & (1 << bit):
                if position >= len(data):
                    raise FormatError("truncated Yaz0 literal")
                output.append(data[position])
                position += 1
                continue
            if position + 2 > len(data):
                raise FormatError("truncated Yaz0 match")
            value = int.from_bytes(data[position : position + 2], "big")
            position += 2
            length, distance = value >> 12, (value & 0xFFF) + 1
            if length:
                length += 2
            else:
                if position >= len(data):
                    raise FormatError("truncated Yaz0 match length")
                length = data[position] + 0x12
                position += 1
            if distance > len(output) or len(output) + length > size:
                raise FormatError("Yaz0 match is outside the output")
            # Repeating the available prefix handles overlapping back-references
            begin = len(output) - distance
            pattern = output[begin : begin + min(distance, length)]
            output.extend((pattern * ((length + len(pattern) - 1) // len(pattern)))[:length])
    check()
    return bytes(output)


def sarc_members(data):
    """Yield names and read-only views without extracting paths to disk."""
    if len(data) < 0x20 or data[:4] != b"SARC" or data[6:8] not in (b"\xff\xfe", b"\xfe\xff"):
        raise FormatError("missing SARC header or byte-order mark")
    endian = "<" if data[6:8] == b"\xff\xfe" else ">"

    def u16(offset):
        return struct.unpack_from(endian + "H", data, offset)[0]

    def u32(offset):
        return struct.unpack_from(endian + "I", data, offset)[0]

    header, base = u16(4), u32(12)
    if (
        header != 0x14
        or u16(16) != 0x100
        or u32(8) != len(data)
        or not header + 20 <= base <= len(data)
    ):
        raise FormatError("invalid SARC size or version")
    if data[header : header + 4] != b"SFAT" or u16(header + 4) != 12:
        raise FormatError("invalid SARC file table")
    count = u16(header + 6)
    strings = header + 12 + count * 16
    if (
        count > 0x3FFF
        or strings + 8 > base
        or data[strings : strings + 4] != b"SFNT"
        or u16(strings + 4) != 8
    ):
        raise FormatError("invalid SARC name table")
    names = set()
    for index in range(count):
        _, attributes, start, end = struct.unpack_from(
            endian + "4I", data, header + 12 + index * 16
        )
        if attributes >> 24 not in (0, 1) or start > end or base + end > len(data):
            raise FormatError("invalid SARC file entry")
        name = f"#{index}"
        if attributes >> 24:
            offset = strings + 8 + (attributes & 0xFFFFFF) * 4
            terminator = data.find(b"\0", offset, min(base, offset + 4096))
            if offset >= base or terminator < 0:
                raise FormatError("unterminated SARC name")
            try:
                name = data[offset:terminator].decode("utf-8")
            except UnicodeDecodeError as error:
                raise FormatError("invalid UTF-8 SARC name") from error
            if not name or name in names:
                raise FormatError("empty or duplicate SARC name")
            names.add(name)
        yield name, memoryview(data)[base + start : base + end].toreadonly()
