"""Construct tiny containers and metadata from original synthetic data."""

import hashlib
import struct


def partition(files, hashed=False, alignment=0x40):
    names = bytearray()
    records = bytearray()
    payload = bytearray()
    for name, data in files:
        record = struct.pack("<QQI", len(payload), len(data), len(names))
        if hashed:
            protected = min(len(data), 0x200)
            record += struct.pack("<IQ", protected, 0) + hashlib.sha256(data[:protected]).digest()
        else:
            record += bytes(4)
        records.extend(record)
        names.extend(name.encode() + b"\0")
        payload.extend(data)
    names.extend(bytes(-(16 + len(records) + len(names)) % alignment))
    return (
        struct.pack("<4sIII", b"HFS0" if hashed else b"PFS0", len(files), len(names), 0)
        + records
        + names
        + payload
    )


def gamecard(files):
    secure = partition(files, hashed=True, alignment=0x200)
    root = partition([("secure", secure)], hashed=True, alignment=0x200)
    count, strings = struct.unpack_from("<II", root, 4)
    root_size = 16 + count * 0x40 + strings
    header = bytearray(0xF000)
    header[0x100:0x104] = b"HEAD"
    header[0x10D] = 0xFA
    header[0x10E] = 1
    struct.pack_into("<II", header, 0x104, (0xF000 + root_size) // 0x200, 0xFFFFFFFF)
    padding = bytes(-(len(header) + len(root)) % 0x200)
    struct.pack_into("<I", header, 0x118, (len(header) + len(root) + len(padding)) // 0x200 - 1)
    struct.pack_into("<QQ", header, 0x130, 0xF000, root_size)
    header[0x140:0x160] = hashlib.sha256(root[:root_size]).digest()
    return bytes(header) + root + padding


def content_name(data, meta=False):
    return hashlib.sha256(data).hexdigest()[:32] + (".cnmt.nca" if meta else ".nca")


def cnmt(contents, title_id=0x0100EA80032EA000, version=0, patch=False, related=None):
    extended_size = 0x18 if patch else 0x10
    if related is None:
        related = title_id - 0x800 if patch else title_id + 0x800
    header = bytearray(0x20 + extended_size)
    struct.pack_into(
        "<QIBBHHH",
        header,
        0,
        title_id,
        version,
        0x81 if patch else 0x80,
        0,
        extended_size,
        len(contents),
        0,
    )
    struct.pack_into("<Q", header, 0x20, related)
    for kind, index, data in contents:
        digest = hashlib.sha256(data).digest()
        header.extend(digest + digest[:16] + len(data).to_bytes(6, "little") + bytes((kind, index)))
    # Retail metadata retains a digest from a different development artifact
    return bytes(header) + hashlib.sha256(b"synthetic development CNMT").digest()
