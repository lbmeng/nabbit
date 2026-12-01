"""Bounded NSO segment inspection, without executing or decrypting input files."""

from dataclasses import dataclass
import hashlib
import struct


class FormatError(ValueError):
    pass


def lz4_block(data: bytes, expected: int) -> bytes:
    """Decode a raw LZ4 block with a strict output bound."""
    output = bytearray()
    pos = 0

    def length(value: int) -> int:
        nonlocal pos
        if value == 15:
            while True:
                if pos == len(data):
                    raise FormatError("truncated LZ4 length")
                extra = data[pos]
                pos += 1
                value += extra
                if value > expected:
                    raise FormatError("LZ4 length exceeds segment size")
                if extra != 255:
                    break
        return value

    while pos < len(data):
        token = data[pos]
        pos += 1
        count = length(token >> 4)
        if pos + count > len(data) or len(output) + count > expected:
            raise FormatError("LZ4 literal is out of bounds")
        output.extend(data[pos : pos + count])
        pos += count
        if pos == len(data):
            break
        if pos + 2 > len(data):
            raise FormatError("truncated LZ4 match offset")
        offset = data[pos] | data[pos + 1] << 8
        pos += 2
        if offset == 0 or offset > len(output):
            raise FormatError("invalid LZ4 match offset")
        count = length(token & 15) + 4
        if len(output) + count > expected:
            raise FormatError("LZ4 match exceeds segment size")
        for _ in range(count):
            output.append(output[-offset])
    if len(output) != expected:
        raise FormatError("LZ4 output size mismatch")
    return bytes(output)


@dataclass(frozen=True)
class Segment:
    name: str
    address: int
    data: bytes
    compressed: bool


@dataclass(frozen=True)
class Nso:
    build_id: str
    segments: tuple[Segment, ...]
    bss_size: int
    sha256: str

    def report(self) -> dict:
        return {
            "build_id": self.build_id,
            "sha256": self.sha256,
            "bss_size": self.bss_size,
            "architecture": "not encoded by the NSO header; inspect NPDM separately",
            "segments": [
                {
                    "name": s.name,
                    "address": s.address,
                    "size": len(s.data),
                    "compressed": s.compressed,
                    "sha256": hashlib.sha256(s.data).hexdigest(),
                }
                for s in self.segments
            ],
            "execution_supported": False,
        }


def parse_nso(raw: bytes, limit: int = 256 * 1024 * 1024) -> Nso:
    if len(raw) < 0x100 or raw[:4] != b"NSO0":
        raise FormatError("missing or truncated NSO0 header")
    version, _, flags = struct.unpack_from("<III", raw, 4)
    if version != 0 or flags & ~0x3F:
        raise FormatError("unsupported NSO version or flags")
    bss = struct.unpack_from("<I", raw, 0x3C)[0]
    total = bss
    segments, memory_ranges, file_ranges = [], [], []
    for i, name in enumerate(("text", "rodata", "data")):
        file_offset, address, size = struct.unpack_from("<III", raw, 0x10 + i * 16)
        compressed = bool(flags & (1 << i))
        stored_size = struct.unpack_from("<I", raw, 0x60 + i * 4)[0] if compressed else size
        total += size
        if total > limit or address + size + (bss if i == 2 else 0) > 1 << 32:
            raise FormatError("NSO image exceeds inspection limit or 32-bit address space")
        if size:
            if file_offset < 0x100 or file_offset + stored_size > len(raw) or stored_size == 0:
                raise FormatError("NSO segment is outside the file")
            file_ranges.append((file_offset, file_offset + stored_size))
        elif stored_size:
            raise FormatError("empty NSO segment has stored data")
        end = address + size + (bss if i == 2 else 0)
        if end > address:
            memory_ranges.append((address, end))
        encoded = raw[file_offset : file_offset + stored_size] if size else b""
        decoded = lz4_block(encoded, size) if compressed and size else encoded
        if flags & (1 << (i + 3)):
            digest = raw[0xA0 + i * 32 : 0xC0 + i * 32]
            if hashlib.sha256(decoded).digest() != digest:
                raise FormatError(f"{name} SHA-256 mismatch")
        segments.append(Segment(name, address, decoded, compressed))
    for ranges in (memory_ranges, file_ranges):
        ordered = sorted(ranges)
        if any(a_end > b_start for (_, a_end), (b_start, _) in zip(ordered, ordered[1:])):
            raise FormatError("NSO segments overlap")
    return Nso(raw[0x40:0x60].hex(), tuple(segments), bss, hashlib.sha256(raw).hexdigest())


def inspect_npdm(raw: bytes) -> dict:
    if len(raw) < 0x80 or raw[:4] != b"META":
        raise FormatError("missing or truncated NPDM META header")
    flags = raw[0xC]
    return {
        "architecture": "aarch64" if flags & 1 else "aarch32",
        "address_space_type": (flags >> 1) & 7,
        "flags": flags,
        "note": "Header inspection only; module instructions and metadata are not validated",
    }
