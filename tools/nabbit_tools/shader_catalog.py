"""Collect a local shader catalog from imported game resources."""

import hashlib
import mmap
import os
from pathlib import Path
import struct
import tempfile

from .archive import RESOURCE_LIMIT, decode_yaz0, decoder_identity, sarc_members
from .nso import FormatError, parse_nso
from .preparation import atomic_json, file_digest, read_json
from .process import PreparationError
from .shader_resources import SPH_STAGES, Shader, bahs_programs, bnsh_programs

MAGIC = b"NSMSHDR\0"
HEADER = struct.Struct("<8sIIIIQ")
STAGE = struct.Struct("<8IQQ")
PROGRAM = struct.Struct("<6I")
ABSENT = 0xFFFFFFFF


class Catalog:
    def __init__(self, check=lambda: None):
        self.shaders = {}
        self.programs = {}
        self.sources = []
        self.check = check
        self.code_size = 0

    def intern(self, shader):
        if shader not in self.shaders:
            if len(self.shaders) >= 65536 or self.code_size + len(shader.code) > RESOURCE_LIMIT:
                raise FormatError("shader catalog exceeds the storage limit")
            self.shaders[shader] = len(self.shaders)
            self.code_size += len(shader.code)
        return self.shaders[shader]

    def add(self, programs, source):
        count = 0
        for program in programs:
            self.check()
            indices = tuple(self.intern(shader) if shader else ABSENT for shader in program)
            self.programs.setdefault(indices, len(self.programs))
            count += 1
            if len(self.shaders) > 65536 or len(self.programs) > 65536:
                raise FormatError("shader catalog exceeds the program limit")
        self.sources.append({"resource": source, "programs": count})

    def scan(self, data, source):
        # Charge every nested view and decoded archive against one resource budget
        budget = [1024 * 1024 * 1024]
        self._scan(data, source, budget, 0)

    def _scan(self, data, source, budget, depth):
        self.check()
        budget[0] -= len(data)
        if depth > 8 or budget[0] < 0:
            raise FormatError("nested resource exceeds the discovery budget")
        if data[:4] == b"Yaz0":
            if len(data) < 16 or int.from_bytes(data[4:8], "big") > budget[0]:
                raise FormatError("Yaz0 resource exceeds the discovery budget")
            data = decode_yaz0(data, check=self.check)
            budget[0] -= len(data)
        if data[:4] == b"SARC":
            if len(data) > RESOURCE_LIMIT:
                raise FormatError("SARC resource exceeds the discovery limit")
            data = bytes(data)
            for name, view in sarc_members(data):
                self._scan(bytes(view), source + "!" + name, budget, depth + 1)
            return
        if data[:4] == b"BAHS":
            if len(data) > RESOURCE_LIMIT:
                raise FormatError("BAHS resource exceeds the discovery limit")
            self.add(bahs_programs(bytes(data)), source)
            return
        position = 0
        while (position := data.find(b"BNSH\0\0\0\0", position)) >= 0:
            self.check()
            if data[position + 0x60 : position + 0x64] != b"grsc":
                if position == 0:
                    raise FormatError("BNSH resource has no shader block")
                position += 8
                continue
            if position + 0x88 > len(data):
                raise FormatError("truncated embedded BNSH")
            size = struct.unpack_from("<I", data, position + 0x1C)[0]
            if size < 0x88 or size > RESOURCE_LIMIT or size > len(data) - position:
                raise FormatError("embedded BNSH size exceeds its resource")
            self.add(bnsh_programs(data[position : position + size]), source + f"@{position:x}")
            position += size

    def scan_file(self, path, source):
        try:
            with Path(path).open("rb") as stream:
                if not stream.seek(0, 2):
                    return
                with mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as data:
                    self.scan(data, source)
        except FormatError as error:
            raise FormatError(f"{source}: {error}") from error

    def merge(self, other, source):
        indices = {old: self.intern(shader) for shader, old in other.shaders.items()}
        for program in other.programs:
            mapped = tuple(indices[index] if index != ABSENT else ABSENT for index in program)
            self.programs.setdefault(mapped, len(self.programs))
            if len(self.programs) > 65536:
                raise FormatError("shader catalog exceeds the program limit")
        self.sources.extend(
            {"resource": source + item["resource"], "programs": item["programs"]}
            for item in other.sources
        )

    def scan_cached(self, path, source, directory):
        before = file_digest(path, self.check)
        target = directory / (before + ".bin")
        reused = False
        try:
            metadata = read_json(target.with_suffix(".json"))
            if target.stat().st_size > RESOURCE_LIMIT:
                raise FormatError("oversized resource catalog")
            encoded = target.read_bytes()
            if hashlib.sha256(encoded).hexdigest() != metadata["binary_sha256"]:
                raise FormatError("resource catalog digest mismatch")
            local = read_catalog(encoded)
            sources = metadata["sources"]
            if not isinstance(sources, list) or any(
                not isinstance(item, dict)
                or not isinstance(item.get("resource"), str)
                or type(item.get("programs")) is not int
                or item["programs"] < 0
                for item in sources
            ):
                raise FormatError("invalid resource catalog sources")
            local.sources = sources
            reused = True
        except (OSError, ValueError, KeyError, TypeError, PreparationError):
            local = Catalog(self.check)
            local.scan_file(path, "")
            if file_digest(path, self.check) != before:
                raise FormatError("resource changed during discovery")
            write_catalog(target, local)
            atomic_json(
                target.with_suffix(".json"),
                {"binary_sha256": file_digest(target), "sources": local.sources},
            )
        self.merge(local, source)
        return reused

    def scan_game(self, game, progress=lambda **event: None, cache=None):
        game = Path(game)
        paths = sorted(path for path in (game / "romfs").rglob("*") if path.is_file())
        if cache is not None:
            inputs = ("archive.py", "nso.py", "shader_resources.py", "shader_catalog.py")
            identity = hashlib.sha256(
                b"".join((Path(__file__).parent / name).read_bytes() for name in inputs)
                + decoder_identity().encode()
            ).hexdigest()
            cache = Path(cache) / identity
            cache.mkdir(parents=True, exist_ok=True)
        reused = 0
        for index, path in enumerate(paths, 1):
            source = path.relative_to(game).as_posix()
            if cache is None:
                self.scan_file(path, source)
            else:
                reused += self.scan_cached(path, source, cache)
            progress(operation="discover-shaders", completed=index, total=len(paths), reused=reused)
        for name in ("main", "sdk"):
            self.check()
            image = parse_nso((game / "exefs" / name).read_bytes())
            for segment in image.segments:
                self.scan(segment.data, "exefs/" + name + "/" + segment.name)
        if not self.shaders:
            raise FormatError("no shaders were discovered in this game")

    def write(self, stream):
        offset = HEADER.size + STAGE.size * len(self.shaders) + PROGRAM.size * len(self.programs)
        offset = (offset + 15) & ~15
        end = offset + sum((len(shader.code) + 15) & ~15 for shader in self.shaders)
        if end > RESOURCE_LIMIT:
            raise FormatError("shader catalog exceeds the output limit")
        stream.write(HEADER.pack(MAGIC, 2, len(self.shaders), len(self.programs), 0, end))
        for shader in self.shaders:
            stream.write(
                STAGE.pack(
                    shader.stage,
                    shader.constant_offset,
                    shader.constant_size,
                    len(shader.code),
                    *shader.local_size,
                    shader.shared_memory,
                    offset,
                    0,
                )
            )
            offset += (len(shader.code) + 15) & ~15
        for program in self.programs:
            stream.write(PROGRAM.pack(*program))
        stream.write(bytes(-stream.tell() % 16))
        for shader in self.shaders:
            self.check()
            stream.write(shader.code)
            stream.write(bytes(-len(shader.code) % 16))

    def report(self):
        return {
            "schema": 1,
            "shaders": len(self.shaders),
            "programs": len(self.programs),
            "stages": {
                str(stage): sum(shader.stage == stage for shader in self.shaders)
                for stage in range(6)
            },
            "sources": self.sources,
            "shader_digest": hashlib.sha256(
                b"".join(hashlib.sha256(shader.code).digest() for shader in self.shaders)
            ).hexdigest(),
        }


def write_catalog(path, catalog):
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    descriptor, temporary = tempfile.mkstemp(prefix=path.name + ".", suffix=".tmp", dir=path.parent)
    try:
        with os.fdopen(descriptor, "wb") as stream:
            catalog.write(stream)
            stream.flush()
            os.fsync(stream.fileno())
        catalog.check()
        os.replace(temporary, path)
    finally:
        Path(temporary).unlink(missing_ok=True)


def read_catalog(data):
    if not HEADER.size <= len(data) <= RESOURCE_LIMIT:
        raise FormatError("invalid shader catalog size")
    magic, version, stages, programs, reserved, size = HEADER.unpack_from(data)
    if (
        magic != MAGIC
        or version not in (1, 2)
        or reserved
        or size != len(data)
        or max(stages, programs) > 65536
    ):
        raise FormatError("invalid shader catalog header")
    position = (HEADER.size + stages * STAGE.size + programs * PROGRAM.size + 15) & ~15
    if position > size:
        raise FormatError("truncated shader catalog tables")
    catalog = Catalog()
    ordered = []
    for index in range(stages):
        stage, constant_offset, constant_size, length, x, y, z, shared, offset, pad = (
            STAGE.unpack_from(data, HEADER.size + index * STAGE.size)
        )
        if (
            stage > 5
            or (shared and (version == 1 or stage != 5))
            or shared > 65536
            or shared % 4
            or pad
            or offset != position
            or not 0 < length <= 16 * 1024 * 1024
            or offset + length > size
            or not 0 < constant_offset <= length
            or constant_size > length - constant_offset
            or min(x, y, z) < 1
            or max(x, y, z) > 1024
            or x * y * z > 1024
        ):
            raise FormatError("invalid cached shader descriptor")
        shader = Shader(
            stage, data[offset : offset + length], constant_offset, constant_size, (x, y, z), shared
        )
        if stage != 5 and (
            length < 0x80
            or constant_offset < 0x80
            or (x, y, z) != (1, 1, 1)
            or shader.code[:4] != b"\x78\x56\x34\x12"
            or SPH_STAGES.get((struct.unpack_from("<I", shader.code, 0x30)[0] >> 10) & 15) != stage
        ):
            raise FormatError("cached graphics shader has an invalid header")
        if shader in catalog.shaders:
            raise FormatError("duplicate cached shader")
        catalog.intern(shader)
        ordered.append(shader)
        position += (length + 15) & ~15
    if position != size:
        raise FormatError("shader catalog payload size mismatch")
    for index in range(programs):
        program = PROGRAM.unpack_from(
            data, HEADER.size + stages * STAGE.size + index * PROGRAM.size
        )
        if (
            all(value == ABSENT for value in program)
            or (program[5] != ABSENT and any(value != ABSENT for value in program[:5]))
            or any(
                value != ABSENT and (value >= stages or ordered[value].stage != stage)
                for stage, value in enumerate(program)
            )
        ):
            raise FormatError("invalid cached shader program")
        catalog.programs.setdefault(program, len(catalog.programs))
    return catalog
