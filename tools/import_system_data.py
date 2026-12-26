"""Import selected system data from a user's firmware ZIP or NCA directory."""

import argparse
from contextlib import contextmanager
import hashlib
import json
from pathlib import Path, PurePosixPath
import re
import shutil
import stat
import struct
import sys
import zipfile

if __name__ == "__main__":
    sys.path.insert(0, str(Path(__file__).resolve().parent))

from nabbit_tools.importer import check_tree
from nabbit_tools.nstool import Nstool
from nabbit_tools.package import ImportFailure
from pack_romfs import pack


MAX_NCA_SIZE = 4 * 1024**3
MAX_ENTRIES = 4096


def read_header_key(path):
    if path.stat().st_size > 1024 * 1024:
        raise ImportFailure("keyset exceeds the size limit")
    for line in path.read_text(encoding="utf-8-sig").splitlines():
        name, separator, value = line.partition("=")
        if separator and name.strip() == "header_key":
            try:
                key = bytes.fromhex(value.split("#", 1)[0].strip())
            except ValueError:
                raise ImportFailure("invalid header_key encoding") from None
            if len(key) in (32, 64):
                return key
            raise ImportFailure("invalid header_key length")
    raise ImportFailure("keyset does not contain header_key")


def identify(stream, size, key):
    from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes

    if size < 0xC00 or size > MAX_NCA_SIZE:
        raise ImportFailure("NCA size is outside the supported range")
    encrypted = stream.read(0x400)
    if len(encrypted) != 0x400:
        raise ImportFailure("truncated NCA header")
    cipher = Cipher(algorithms.AES(key), modes.XTS((1).to_bytes(16, "big"))).decryptor()
    header = cipher.update(encrypted[0x200:]) + cipher.finalize()
    if header[:4] not in (b"NCA2", b"NCA3"):
        raise ImportFailure("cannot decrypt an NCA header with this keyset")
    if struct.unpack_from("<Q", header, 8)[0] != size:
        raise ImportFailure("NCA header size differs from its file size")
    return struct.unpack_from("<Q", header, 0x10)[0], header[5]


def validate_member(entry):
    path = PurePosixPath(entry.filename)
    if (
        path.is_absolute()
        or ".." in path.parts
        or "\\" in entry.filename
        or ":" in entry.filename
        or stat.S_ISLNK(entry.external_attr >> 16)
    ):
        raise ImportFailure("unsafe firmware ZIP entry")


@contextmanager
def nca_entries(source):
    if source.is_dir():
        check_tree(source)
        entries = sorted(source.rglob("*.nca"))
        if len(entries) > MAX_ENTRIES:
            raise ImportFailure("too many firmware NCAs")
        yield [(p.name, p.stat().st_size, p.open) for p in entries]
    else:
        with zipfile.ZipFile(source) as archive:
            entries = archive.infolist()
            if len(entries) > MAX_ENTRIES:
                raise ImportFailure("too many firmware ZIP entries")
            result = []
            for entry in entries:
                validate_member(entry)
                if not entry.is_dir() and entry.filename.lower().endswith(".nca"):
                    result.append(
                        (
                            PurePosixPath(entry.filename).name,
                            entry.file_size,
                            lambda mode, e=entry: archive.open(e, "r"),
                        )
                    )
            yield result


def select_archives(entries, key, identifiers):
    selected = {}
    for name, size, opener in entries:
        with opener("rb") as stream:
            identifier, content_type = identify(stream, size, key)
        if identifier not in identifiers or content_type not in (4, 5):
            continue
        if identifier in selected:
            raise ImportFailure(f"multiple data NCAs for {identifier:016x}")
        selected[identifier] = (name, size, opener)
    missing = identifiers - selected.keys()
    if missing:
        raise ImportFailure(
            "missing system data: " + ", ".join(f"{i:016x}" for i in sorted(missing))
        )
    return selected


def import_data(source, keys, nstool, output, work, identifiers):
    source, keys = source.resolve(strict=True), keys.resolve(strict=True)
    if output.exists():
        raise ImportFailure("output directory already exists; choose a new destination")
    work.mkdir(parents=True, exist_ok=False)
    backend = Nstool([str(nstool.resolve(strict=True))], keys, work)
    backend.check_version()
    key = read_header_key(keys)
    staged = work / "system"
    staged.mkdir()
    manifest = {"schema": 1, "archives": []}
    with nca_entries(source) as entries:
        selected = select_archives(entries, key, identifiers)
        for identifier, (name, size, opener) in sorted(selected.items()):
            if not re.fullmatch(r"[0-9a-fA-F]{32}\.nca", name):
                raise ImportFailure("system NCA filename must contain its content hash")
            archive = work / f"{identifier:016x}.nca"
            digest, count = hashlib.sha256(), 0
            with opener("rb") as stream, archive.open("xb") as destination:
                while block := stream.read(1024 * 1024):
                    count += len(block)
                    if count > size:
                        raise ImportFailure("NCA exceeds its declared size")
                    digest.update(block)
                    destination.write(block)
            if count != size or digest.hexdigest()[:32] != name[:32].lower():
                raise ImportFailure("system NCA content hash or size mismatch")
            extracted = work / f"{identifier:016x}"
            backend.extract(archive, extracted)
            check_tree(extracted)
            roots = [
                p for p in extracted.iterdir() if p.is_dir() and p.name in ("0", "1", "2", "3")
            ]
            if len(roots) != 1:
                raise ImportFailure("system data NCA must have exactly one RomFS partition")
            filename = f"{identifier:016x}.bin"
            pack(roots[0], staged / filename)
            manifest["archives"].append(
                {
                    "data_id": f"{identifier:016x}",
                    "nca_sha256": digest.hexdigest(),
                    "image": filename,
                    "image_size": (staged / filename).stat().st_size,
                }
            )
    (staged / "import.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    output.parent.mkdir(parents=True, exist_ok=True)
    shutil.copytree(staged, output)
    return manifest


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("--keys", type=Path, required=True)
    parser.add_argument("--nstool", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument(
        "--data-id", action="append", help="hexadecimal system data ID; default: MiiModel"
    )
    args = parser.parse_args()
    try:
        identifiers = {int(value, 16) for value in (args.data_id or ["0100000000000802"])}
        if any(value < 0 or value > 0xFFFFFFFFFFFFFFFF for value in identifiers):
            raise ImportFailure("system data ID exceeds 64 bits")
        result = import_data(
            args.source, args.keys, args.nstool, args.output, args.work.resolve(), identifiers
        )
        for archive in result["archives"]:
            print(f"Imported {archive['data_id']}: {archive['image_size']} bytes")
    except (ImportFailure, OSError, ValueError, zipfile.BadZipFile) as error:
        parser.exit(1, f"System data import failed: {error}\n")


if __name__ == "__main__":
    main()
