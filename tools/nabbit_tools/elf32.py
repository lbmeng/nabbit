"""Inspect MOD0 and ELF32 metadata in an explicitly identified AArch32 NSO."""

from collections import Counter
import struct

from .nso import FormatError, Nso


DT_NULL, DT_NEEDED, DT_PLTRELSZ, DT_HASH = 0, 1, 2, 4
DT_STRTAB, DT_SYMTAB, DT_RELA, DT_RELASZ = 5, 6, 7, 8
DT_RELAENT, DT_STRSZ, DT_SYMENT, DT_INIT, DT_FINI = 9, 10, 11, 12, 13
DT_SONAME, DT_REL, DT_RELSZ, DT_RELENT, DT_PLTREL = 14, 17, 18, 19, 20
DT_JMPREL, DT_INIT_ARRAY, DT_FINI_ARRAY = 23, 25, 26
DT_INIT_ARRAYSZ, DT_FINI_ARRAYSZ = 27, 28
DT_PREINIT_ARRAY, DT_PREINIT_ARRAYSZ = 32, 33

RELOCATION_NAMES = {
    0: "R_ARM_NONE",
    2: "R_ARM_ABS32",
    3: "R_ARM_REL32",
    17: "R_ARM_TLS_DTPMOD32",
    18: "R_ARM_TLS_DTPOFF32",
    19: "R_ARM_TLS_TPOFF32",
    20: "R_ARM_COPY",
    21: "R_ARM_GLOB_DAT",
    22: "R_ARM_JUMP_SLOT",
    23: "R_ARM_RELATIVE",
    160: "R_ARM_IRELATIVE",
}

MAX_ENTRIES = 1_000_000
MAX_TABLE_BYTES = 32 * 1024 * 1024
MAX_NAME_BYTES = 4096


class Image:
    """Read mapped ranges without allocating gaps in a sparse NSO image."""

    def __init__(self, nso: Nso):
        self.nso = nso
        self.segments = sorted(nso.segments, key=lambda segment: segment.address)
        data = next(segment for segment in nso.segments if segment.name == "data")
        self.bss_start = data.address + len(data.data)
        self.bss_end = self.bss_start + nso.bss_size

    def read(self, address: int, size: int, *, zero_bss: bool = False) -> bytes:
        if address < 0 or size < 0 or address + size > 1 << 32:
            raise FormatError("ELF32 range exceeds the 32-bit address space")
        if size > MAX_TABLE_BYTES:
            raise FormatError("ELF32 table exceeds the inspection limit")
        output = bytearray()
        while size:
            for segment in self.segments:
                offset = address - segment.address
                if 0 <= offset < len(segment.data):
                    count = min(size, len(segment.data) - offset)
                    output.extend(segment.data[offset : offset + count])
                    break
            else:
                if not zero_bss or not self.bss_start <= address < self.bss_end:
                    raise FormatError(
                        f"ELF32 range at 0x{address:x} is not backed by an NSO segment"
                    )
                count = min(size, self.bss_end - address)
                output.extend(bytes(count))
            address += count
            size -= count
        return bytes(output)

    def unpack(self, layout: str, address: int):
        return struct.unpack(layout, self.read(address, struct.calcsize(layout)))


def _dynamic(image: Image, address: int) -> tuple[dict[int, int], list[int]]:
    tags, needed = {}, []
    for index in range(65536):
        tag, value = image.unpack("<iI", address + index * 8)
        if tag == DT_NULL:
            return tags, needed
        if tag == DT_NEEDED:
            needed.append(value)
        elif tag in tags:
            raise FormatError(f"duplicate ELF32 dynamic tag {tag}")
        else:
            tags[tag] = value
    raise FormatError("ELF32 dynamic table has no terminator within its limit")


def _require(tags: dict[int, int], *required: int) -> None:
    if any(tag not in tags for tag in required):
        raise FormatError("ELF32 dynamic table is missing required companion tags")


def _symbols(image: Image, tags: dict[int, int], needed: list[int]):
    has_symbols = DT_SYMTAB in tags or DT_HASH in tags
    if has_symbols:
        _require(tags, DT_HASH, DT_SYMTAB, DT_SYMENT, DT_STRTAB, DT_STRSZ)
        if tags[DT_SYMENT] != 16:
            raise FormatError("unsupported ELF32 symbol entry size")
    has_strings = (
        has_symbols or needed or DT_SONAME in tags or DT_STRTAB in tags or DT_STRSZ in tags
    )
    strings = b""
    if has_strings:
        _require(tags, DT_STRTAB, DT_STRSZ)
        strings = image.read(tags[DT_STRTAB], tags[DT_STRSZ])
        if not strings or strings[0] != 0 or strings[-1] != 0:
            raise FormatError("ELF32 string table is not NUL bounded")
    name_bytes = 0

    def name(offset: int) -> str:
        nonlocal name_bytes
        if not 0 <= offset < len(strings):
            raise FormatError("ELF32 string offset is outside the string table")
        end = strings.find(b"\0", offset, offset + MAX_NAME_BYTES)
        if end < 0:
            raise FormatError("ELF32 symbol or dependency name is unterminated or too long")
        name_bytes += end - offset
        if name_bytes > MAX_TABLE_BYTES:
            raise FormatError("ELF32 names exceed the inspection limit")
        return strings[offset:end].decode("utf-8", "replace")

    dependencies = [name(offset) for offset in needed]
    soname = name(tags[DT_SONAME]) if DT_SONAME in tags else None
    symbols = []
    if has_symbols:
        buckets, count = image.unpack("<II", tags[DT_HASH])
        if not 0 < buckets <= MAX_ENTRIES or not 0 < count <= MAX_ENTRIES:
            raise FormatError("ELF32 hash table count is outside the inspection limits")
        hashes = image.read(tags[DT_HASH] + 8, 4 * (buckets + count))
        if any(index >= count for (index,) in struct.iter_unpack("<I", hashes)):
            raise FormatError("ELF32 hash table contains an invalid symbol index")
        table = image.read(tags[DT_SYMTAB], count * 16)
        if any(table[:16]):
            raise FormatError("ELF32 symbol zero is not the reserved null entry")
        for offset, value, size, info, other, section in struct.iter_unpack("<IIIBBH", table):
            symbols.append(
                {
                    "name": name(offset),
                    "value": value,
                    "size": size,
                    "binding": info >> 4,
                    "type": info & 15,
                    "visibility": other & 3,
                    "section": section,
                }
            )
    return symbols, dependencies, soname


def _relocations(image: Image, tags: dict[int, int], symbol_count: int) -> list[dict]:
    descriptions = []
    for label, pointer, length, entry, width in (
        ("REL", DT_REL, DT_RELSZ, DT_RELENT, 8),
        ("RELA", DT_RELA, DT_RELASZ, DT_RELAENT, 12),
    ):
        if pointer not in tags and length not in tags:
            continue
        _require(tags, pointer, length, entry)
        if tags[entry] != width:
            raise FormatError(f"unsupported ELF32 {label} entry size")
        descriptions.append((label, tags[pointer], tags[length], width))
    if DT_JMPREL in tags or DT_PLTRELSZ in tags:
        _require(tags, DT_JMPREL, DT_PLTRELSZ, DT_PLTREL)
        if tags[DT_PLTREL] not in (DT_REL, DT_RELA):
            raise FormatError("unsupported ELF32 PLT relocation encoding")
        width = 8 if tags[DT_PLTREL] == DT_REL else 12
        descriptions.append(("JMPREL", tags[DT_JMPREL], tags[DT_PLTRELSZ], width))
    tables, total = [], 0
    for label, address, size, width in descriptions:
        count = size // width
        total += count
        if size % width or total > MAX_ENTRIES:
            raise FormatError("ELF32 relocation count is misaligned or exceeds the limit")
        data = image.read(address, size)
        types, referenced = Counter(), set()
        for index in range(count):
            target, info = struct.unpack_from("<II", data, index * width)
            kind, symbol = info & 255, info >> 8
            if symbol and symbol >= symbol_count:
                raise FormatError("ELF32 relocation references an invalid symbol index")
            if kind:
                # Unknown relocation widths are not inferred from their type number
                span = 4 if kind in RELOCATION_NAMES and kind != 20 else 1
                image.read(target, span, zero_bss=True)
            if symbol:
                referenced.add(symbol)
            types[kind] += 1
        tables.append(
            {
                "table": label,
                "address": address,
                "count": count,
                "encoding": "REL" if width == 8 else "RELA",
                "types": [
                    {"type": kind, "name": RELOCATION_NAMES.get(kind, "unknown"), "count": number}
                    for kind, number in sorted(types.items())
                ],
                "referenced_symbols": sorted(referenced),
            }
        )
    return tables


def inspect_aarch32(nso: Nso) -> dict:
    """Return metadata, not an execution or instruction-coverage claim."""
    image = Image(nso)
    (mod0,) = image.unpack("<I", 4)
    if mod0 % 4:
        raise FormatError("MOD0 address is not word aligned")
    magic, *offsets = image.unpack("<4s6i", mod0)
    if magic != b"MOD0":
        raise FormatError("missing MOD0 header")
    dynamic, bss_start, bss_end, unwind_start, unwind_end, module_object = (
        mod0 + offset for offset in offsets
    )
    if any(not 0 <= value < 1 << 32 for value in (dynamic, module_object)) or any(
        not 0 <= value <= 1 << 32 for value in (bss_start, bss_end, unwind_start, unwind_end)
    ):
        raise FormatError("MOD0 relative offset exceeds the 32-bit address space")
    if bss_start > bss_end or not image.bss_start <= bss_start <= bss_end <= image.bss_end:
        raise FormatError("MOD0 BSS extent is outside the NSO BSS")
    if (
        dynamic % 4
        or unwind_start % 4
        or unwind_end < unwind_start
        or (unwind_end - unwind_start) % 8
    ):
        raise FormatError("MOD0 dynamic or unwind extent is misaligned")
    tags, needed = _dynamic(image, dynamic)
    symbols, dependencies, soname = _symbols(image, tags, needed)
    relocations = _relocations(image, tags, len(symbols))
    arrays = []
    for label, pointer, length in (
        ("init", DT_INIT_ARRAY, DT_INIT_ARRAYSZ),
        ("fini", DT_FINI_ARRAY, DT_FINI_ARRAYSZ),
        ("preinit", DT_PREINIT_ARRAY, DT_PREINIT_ARRAYSZ),
    ):
        if pointer not in tags and length not in tags:
            continue
        _require(tags, pointer, length)
        size = tags[length]
        if size % 4 or size // 4 > MAX_ENTRIES:
            raise FormatError("ELF32 initializer array has an invalid size")
        image.read(tags[pointer], size)
        arrays.append({"kind": label, "address": tags[pointer], "count": size // 4})
    text = next(segment for segment in nso.segments if segment.name == "text")
    text_end = text.address + len(text.data)

    def code_address(address: int) -> bool:
        return text.address <= (address & ~1) < text_end

    for tag in (DT_INIT, DT_FINI):
        if tags.get(tag, 0) and not code_address(tags[tag]):
            raise FormatError("ELF32 initializer is outside the text segment")
    unwind_size = unwind_end - unwind_start
    if unwind_size // 8 > MAX_ENTRIES:
        raise FormatError("ARM exidx table exceeds the inspection limit")
    unwind = image.read(unwind_start, unwind_size)
    seeds = set()
    previous = -1
    ordered = True
    for index in range(unwind_size // 8):
        (prel31,) = struct.unpack_from("<I", unwind, index * 8)
        if prel31 >> 31:
            raise FormatError("ARM exidx function PREL31 has its reserved bit set")
        relative = (prel31 & 0x3FFFFFFF) - (prel31 & 0x40000000)
        address = unwind_start + index * 8 + relative
        # An exidx table may end with a sentinel pointing just past the code
        sentinel = index == unwind_size // 8 - 1 and address == text_end
        if not code_address(address) and not sentinel:
            raise FormatError("ARM exidx function is outside the text segment")
        ordered = ordered and address > previous
        previous = address
        if not sentinel:
            seeds.add(address)
    for symbol in symbols:
        if symbol["section"] not in (0, 0xFFF1, 0xFFF2) and symbol["type"] == 2:
            if not code_address(symbol["value"]):
                raise FormatError("ELF32 function symbol is outside the text segment")
            seeds.add(symbol["value"])
    imports = [symbol for symbol in symbols if symbol["name"] and symbol["section"] == 0]
    exports = [
        symbol
        for symbol in symbols
        if symbol["name"]
        and symbol["section"]
        and symbol["binding"] in (1, 2)
        and symbol["visibility"] in (0, 3)
    ]
    return {
        "architecture": "aarch32",
        "mod0_address": mod0,
        "dynamic_address": dynamic,
        "bss": {"start": bss_start, "end": bss_end},
        "module_object": module_object,
        "dynamic_tags": [{"tag": tag, "value": value} for tag, value in sorted(tags.items())],
        "needed": dependencies,
        "soname": soname,
        "symbol_count": len(symbols),
        "imports": imports,
        "exports": exports,
        "relocations": relocations,
        "initializers": {"init": tags.get(DT_INIT), "fini": tags.get(DT_FINI), "arrays": arrays},
        "unwind": {
            "format": "ARM exidx",
            "address": unwind_start,
            "entries": unwind_size // 8,
            "ordered": ordered,
        },
        "function_seeds": sorted(seeds),
        "thumb_seed_count": sum(address & 1 for address in seeds),
        "note": "Metadata seeds only; no disassembly, relocation application or execution",
        "execution_supported": False,
    }
