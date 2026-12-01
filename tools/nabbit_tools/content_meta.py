"""Select application content by CNMT identity instead of NCA file size."""

from dataclasses import dataclass
import struct

from .package import ImportFailure

NABBIT_TITLE_ID = 0x0100EA80032EA000
APPLICATION = 0x80
PATCH = 0x81
PROGRAM = 1
CONTROL = 3


@dataclass(frozen=True)
class Content:
    digest: str
    content_id: str
    size: int
    kind: int
    index: int


@dataclass(frozen=True)
class ContentMeta:
    title_id: int
    version: int
    kind: int
    related_id: int
    contents: tuple[Content, ...]
    digest: str

    def content(self, kind: int, index: int = 0) -> Content | None:
        return next(
            (item for item in self.contents if item.kind == kind and item.index == index), None
        )


def parse_cnmt(data: bytes) -> ContentMeta:
    if not 0x20 <= len(data) <= 4 * 1024 * 1024:
        raise ImportFailure("CNMT is truncated or exceeds the metadata limit")
    title_id, version, kind, platform, extended, count, meta_count = struct.unpack_from(
        "<QIBBHHH", data
    )
    if kind not in (APPLICATION, PATCH):
        raise ImportFailure("only Application and Patch CNMT records are supported")
    if platform != 0 or data[0x16] != 0:
        raise ImportFailure("unsupported CNMT platform or fragment-only update")
    expected_extended = 0x10 if kind == APPLICATION else 0x18
    if extended != expected_extended or len(data) < 0x20 + extended:
        raise ImportFailure("unsupported CNMT extended header")
    related_id = struct.unpack_from("<Q", data, 0x20)[0]
    extra_size = struct.unpack_from("<I", data, 0x2C)[0] if kind == PATCH else 0
    content_offset = 0x20 + extended
    expected_size = content_offset + count * 0x38 + meta_count * 0x10 + extra_size + 32
    if len(data) != expected_size:
        raise ImportFailure("CNMT table lengths do not match the file")
    # Production CNMT retains its development digest, not a hash of these bytes
    contents, ids, slots = [], set(), set()
    for i in range(count):
        record = data[content_offset + i * 0x38 : content_offset + (i + 1) * 0x38]
        content_id = record[0x20:0x30].hex()
        size = int.from_bytes(record[0x30:0x36], "little")
        content_kind, index = record[0x36:0x38]
        if not size or content_id in ids:
            raise ImportFailure("CNMT has duplicate or empty content")
        slot = (content_kind, index)
        if content_kind in (PROGRAM, CONTROL) and slot in slots:
            raise ImportFailure("CNMT has ambiguous Program or Control content")
        ids.add(content_id)
        slots.add(slot)
        contents.append(Content(record[:32].hex(), content_id, size, content_kind, index))
    return ContentMeta(title_id, version, kind, related_id, tuple(contents), data[-32:].hex())


def select_base(records: list[ContentMeta], title_id: int) -> ContentMeta:
    matches = [meta for meta in records if meta.kind == APPLICATION and meta.title_id == title_id]
    if len(matches) != 1:
        raise ImportFailure(
            f"expected one base Application for title {title_id:016x}; found {len(matches)}"
        )
    base = matches[0]
    if base.content(PROGRAM) is None:
        raise ImportFailure("base Application has no Program content at index 0")
    return base


def select_patch(
    records: list[ContentMeta], base: ContentMeta, required: bool
) -> ContentMeta | None:
    matches = [
        meta
        for meta in records
        if meta.kind == PATCH
        and meta.related_id == base.title_id
        and meta.title_id == base.related_id
    ]
    if not matches:
        if required:
            raise ImportFailure("update has no matching Patch for the selected Application")
        return None
    newest = max(meta.version for meta in matches)
    matches = [meta for meta in matches if meta.version == newest]
    if len(matches) != 1:
        raise ImportFailure("multiple Patch records claim the same newest version")
    patch = matches[0]
    if patch.version <= base.version:
        if required:
            raise ImportFailure("update version is not newer than the selected base")
        return None
    if patch.content(PROGRAM) is None:
        raise ImportFailure("Patch has no complete Program content at index 0")
    return patch
