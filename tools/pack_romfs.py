"""Build a local, read-only RomFS storage image from imported game files."""

import argparse
from dataclasses import dataclass, field
from pathlib import Path
import shutil
import struct
import sys


EMPTY = 0xFFFFFFFF
DATA_START = 0x200


def align(value, alignment):
    return (value + alignment - 1) & -alignment


def name_hash(parent, name):
    value = parent ^ 123456789
    for byte in name:
        value = (((value >> 5) | (value << 27)) ^ byte) & 0xFFFFFFFF
    return value


@dataclass
class Entry:
    path: Path
    name: bytes
    parent: object = None
    directories: list = field(default_factory=list)
    files: list = field(default_factory=list)
    offset: int = 0
    sibling: int = EMPTY
    data_offset: int = 0
    size: int = 0


def pack(source, output):
    source, output = source.resolve(), output.resolve()
    if output.is_relative_to(source):
        raise ValueError("RomFS output must be outside its input tree")
    directories, files = [], []

    def scan(path, parent=None):
        node = Entry(path, path.name.encode("utf-8") if parent else b"", parent)
        directories.append(node)
        for child in sorted(path.iterdir(), key=lambda item: item.name.encode("utf-8")):
            if child.is_symlink() or getattr(child, "is_junction", lambda: False)():
                raise ValueError("RomFS source contains a filesystem link")
            if child.is_dir():
                node.directories.append(scan(child, node))
            elif child.is_file():
                entry = Entry(child, child.name.encode("utf-8"), node, size=child.stat().st_size)
                node.files.append(entry)
                files.append(entry)
            else:
                raise ValueError("RomFS source contains a non-regular entry")
        return node

    scan(source)
    directory_size = file_size = data_size = 0
    for entry in directories:
        entry.offset = directory_size
        directory_size += 24 + align(len(entry.name), 4)
    for entry in files:
        entry.offset = file_size
        file_size += 32 + align(len(entry.name), 4)
        entry.data_offset = align(data_size, 16)
        data_size = entry.data_offset + entry.size
    if directory_size >= EMPTY or file_size >= EMPTY:
        raise ValueError("RomFS metadata exceeds its 32-bit offset range")
    for directory in directories:
        for children in (directory.directories, directory.files):
            for first, following in zip(children, children[1:]):
                first.sibling = following.offset
    directory_buckets = [EMPTY] * max(3, len(directories) | 1)
    file_buckets = [EMPTY] * max(3, len(files) | 1)
    directory_table, file_table = bytearray(directory_size), bytearray(file_size)
    for entry in directories:
        parent = entry.parent.offset if entry.parent else 0
        bucket = name_hash(parent, entry.name) % len(directory_buckets)
        struct.pack_into(
            "<6I",
            directory_table,
            entry.offset,
            parent,
            entry.sibling,
            entry.directories[0].offset if entry.directories else EMPTY,
            entry.files[0].offset if entry.files else EMPTY,
            directory_buckets[bucket],
            len(entry.name),
        )
        directory_table[entry.offset + 24 : entry.offset + 24 + len(entry.name)] = entry.name
        directory_buckets[bucket] = entry.offset
    for entry in files:
        bucket = name_hash(entry.parent.offset, entry.name) % len(file_buckets)
        struct.pack_into(
            "<IIQQII",
            file_table,
            entry.offset,
            entry.parent.offset,
            entry.sibling,
            entry.data_offset,
            entry.size,
            file_buckets[bucket],
            len(entry.name),
        )
        file_table[entry.offset + 32 : entry.offset + 32 + len(entry.name)] = entry.name
        file_buckets[bucket] = entry.offset
    directory_hash_offset = align(DATA_START + data_size, 4)
    directory_offset = directory_hash_offset + len(directory_buckets) * 4
    file_hash_offset = directory_offset + directory_size
    file_offset = file_hash_offset + len(file_buckets) * 4
    header = struct.pack(
        "<10Q",
        0x50,
        directory_hash_offset,
        len(directory_buckets) * 4,
        directory_offset,
        directory_size,
        file_hash_offset,
        len(file_buckets) * 4,
        file_offset,
        file_size,
        DATA_START,
    )
    output.parent.mkdir(parents=True, exist_ok=True)
    temporary = output.with_name(output.name + ".partial")
    with temporary.open("wb") as destination:
        destination.write(header)
        for entry in files:
            destination.seek(DATA_START + entry.data_offset)
            with entry.path.open("rb") as original:
                shutil.copyfileobj(original, destination, 1024 * 1024)
            if destination.tell() != DATA_START + entry.data_offset + entry.size:
                raise ValueError("RomFS input size changed while packing")
        destination.seek(directory_hash_offset)
        destination.write(struct.pack(f"<{len(directory_buckets)}I", *directory_buckets))
        destination.write(directory_table)
        destination.write(struct.pack(f"<{len(file_buckets)}I", *file_buckets))
        destination.write(file_table)
    temporary.replace(output)
    return len(files), len(directories)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    files, directories = pack(args.source, args.output)
    sys.stdout.reconfigure(encoding="utf-8", errors="backslashreplace")
    print(f"Packed {files} files and {directories} directories into {args.output.resolve()}")
