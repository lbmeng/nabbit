"""Bounded PFS0/HFS0 readers for uncompressed NSP and retail-layout XCI."""

from dataclasses import dataclass
import hashlib
from pathlib import Path
import re
import struct


class ImportFailure(RuntimeError):
    pass


def safe_component(name: str) -> bool:
    if not name or name in (".", "..") or name[-1] in " .":
        return False
    if any(ord(c) < 32 or c in '/\\:<>"|?*' for c in name):
        return False
    return not re.fullmatch(r"CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9]", name.split(".")[0], re.IGNORECASE)


@dataclass(frozen=True)
class Entry:
    name: str
    offset: int
    size: int


class Package:
    MAX_FILES = 4096
    MAX_HEADER = 2 * 1024 * 1024

    def __init__(self, path: Path):
        self.path = Path(path).resolve(strict=True)
        if not self.path.is_file():
            raise ImportFailure("container must be a regular file")
        if self.path.suffix.lower() not in (".nsp", ".xci"):
            raise ImportFailure("expected an uncompressed .nsp or .xci file")
        self.file = self.path.open("rb")
        try:
            self.size = self.file.seek(0, 2)
            if self.path.suffix.lower() == ".nsp":
                self.kind = "nsp"
                self.entries, _ = self._partition(0, self.size, b"PFS0")
            else:
                self.kind = "xci"
                header = self._read(0, 0x200)
                if header[0x100:0x104] != b"HEAD":
                    raise ImportFailure("expected a retail-layout XCI HEAD header")
                root_offset, root_hash_size = struct.unpack_from("<QQ", header, 0x130)
                valid_end = (struct.unpack_from("<I", header, 0x118)[0] + 1) * 0x200
                if root_offset < 0x200 or not 16 <= root_hash_size <= self.MAX_HEADER:
                    raise ImportFailure("invalid XCI root partition extent")
                if (
                    not root_offset < valid_end <= self.size
                    or root_hash_size > valid_end - root_offset
                ):
                    raise ImportFailure("invalid XCI valid-data extent")
                root, header_size = self._partition(root_offset, valid_end - root_offset, b"HFS0")
                if root_hash_size < header_size:
                    raise ImportFailure("XCI root hash does not cover its partition header")
                if self._hash(root_offset, root_hash_size) != header[0x140:0x160]:
                    raise ImportFailure("XCI root header hash mismatch")
                secure = root.get("secure")
                if secure is None:
                    raise ImportFailure("XCI has no secure partition")
                self.entries, _ = self._partition(secure.offset, secure.size, b"HFS0")
        except BaseException:
            self.file.close()
            raise

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.file.close()

    def _read(self, offset: int, size: int) -> bytes:
        if offset < 0 or size < 0 or offset + size > self.size:
            raise ImportFailure("container range is outside the file")
        self.file.seek(offset)
        data = self.file.read(size)
        if len(data) != size:
            raise ImportFailure("container changed or was truncated while reading")
        return data

    def _hash(self, offset: int, size: int) -> bytes:
        digest = hashlib.sha256()
        while size:
            count = min(size, 1024 * 1024)
            digest.update(self._read(offset, count))
            offset += count
            size -= count
        return digest.digest()

    def _partition(self, offset: int, size: int, magic: bytes) -> tuple[dict[str, Entry], int]:
        if size < 16 or offset < 0 or offset + size > self.size:
            raise ImportFailure("invalid partition range")
        header = self._read(offset, 16)
        if header[:4] != magic:
            raise ImportFailure(f"expected {magic.decode()} partition header")
        count, string_size, reserved = struct.unpack_from("<III", header, 4)
        entry_size = 0x40 if magic == b"HFS0" else 0x18
        header_size = 16 + count * entry_size + string_size
        if reserved or count > self.MAX_FILES or header_size > min(size, self.MAX_HEADER):
            raise ImportFailure("partition table exceeds limits or has reserved fields set")
        table = self._read(offset + 16, count * entry_size)
        strings = self._read(offset + 16 + count * entry_size, string_size)
        data_offset = offset + header_size
        entries, ranges = {}, []
        for i in range(count):
            record = table[i * entry_size : (i + 1) * entry_size]
            relative, length, name_offset = struct.unpack_from("<QQI", record)
            if name_offset >= len(strings):
                raise ImportFailure("partition name offset is outside the string table")
            end = strings.find(b"\0", name_offset)
            if end < 0 or end - name_offset > 255:
                raise ImportFailure("partition filename is unterminated or too long")
            try:
                name = strings[name_offset:end].decode("utf-8")
            except UnicodeDecodeError as error:
                raise ImportFailure("invalid UTF-8 partition filename") from error
            if not safe_component(name) or name.casefold() in entries:
                raise ImportFailure("unsafe or duplicate partition filename")
            start = data_offset + relative
            if start > offset + size or length > offset + size - start:
                raise ImportFailure("partition member is outside its containing partition")
            if length:
                ranges.append((start, start + length))
            if magic == b"HFS0":
                protected = struct.unpack_from("<I", record, 0x14)[0]
                if any(record[0x18:0x20]) or protected > length:
                    raise ImportFailure("unsupported HFS0 hash region")
                if self._hash(start, protected) != record[0x20:0x40]:
                    raise ImportFailure("HFS0 member hash mismatch")
            elif any(record[0x14:0x18]):
                raise ImportFailure("PFS0 reserved entry field is nonzero")
            entries[name.casefold()] = Entry(name, start, length)
        ranges.sort()
        if any(a[1] > b[0] for a, b in zip(ranges, ranges[1:])):
            raise ImportFailure("partition members overlap")
        return entries, header_size

    def copy(
        self,
        entry: Entry,
        destination: Path,
        *,
        size: int | None = None,
        digest: str | None = None,
        limit: int = 64 * 1024**3,
    ) -> str:
        if self.entries.get(entry.name.casefold()) != entry:
            raise ImportFailure("entry does not belong to this package")
        if entry.size > limit or size is not None and entry.size != size:
            raise ImportFailure("content size mismatch or extraction limit exceeded")
        actual = hashlib.sha256()
        with destination.open("xb") as output:
            remaining, offset = entry.size, entry.offset
            while remaining:
                block = self._read(offset, min(remaining, 1024 * 1024))
                output.write(block)
                actual.update(block)
                remaining -= len(block)
                offset += len(block)
        result = actual.hexdigest()
        if digest is not None and result != digest:
            raise ImportFailure("content SHA-256 does not match CNMT")
        return result
