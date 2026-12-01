"""Generate encrypted test NCAs using invented keys and original file contents."""

import hashlib
import struct

from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes

from import_fixtures import cnmt, content_name, partition
from test_nso import fixture as nso_fixture

TITLE_ID = 0x0100EA80032EA000
HEADER_KEY = hashlib.sha256(b"NSMBUD synthetic header key, never a console key").digest()
AREA_KEY = hashlib.sha256(b"NSMBUD synthetic key area").digest()[:16]
BODY_KEY = hashlib.sha256(b"NSMBUD synthetic body key").digest()[:16]
TICKET_KEY = hashlib.sha256(b"NSMBUD synthetic ticket common key").digest()[:16]
RIGHTS_ID = hashlib.sha256(b"NSMBUD synthetic rights ID").digest()[:16]


def encrypt(data, key, mode):
    cipher = Cipher(algorithms.AES(key), mode).encryptor()
    return cipher.update(data) + cipher.finalize()


def keyset(body=True):
    data = "header_key = " + HEADER_KEY.hex() + "\n"
    if body:
        data += "key_area_key_application_00 = " + AREA_KEY.hex() + "\n"
        data += "ticket_commonkey_00 = " + TICKET_KEY.hex() + "\n"
    return data


def romfs(files):
    records, payload = bytearray(), bytearray()
    offsets, offset = [], 0
    for name, _ in files:
        offsets.append(offset)
        offset += (32 + len(name.encode()) + 3) & ~3
    for i, (name, data) in enumerate(files):
        encoded = name.encode()
        sibling = offsets[i + 1] if i + 1 < len(files) else 0xFFFFFFFF
        records.extend(
            struct.pack("<IIQQII", 0, sibling, len(payload), len(data), sibling, len(encoded))
        )
        records.extend(encoded)
        records.extend(bytes(-len(records) % 4))
        payload.extend(data)
    root = struct.pack("<6I", 0, 0xFFFFFFFF, 0xFFFFFFFF, 0 if files else 0xFFFFFFFF, 0xFFFFFFFF, 0)
    directory_bucket = 0x50
    directory_table = directory_bucket + 4
    file_bucket = directory_table + len(root)
    file_table = file_bucket + 4
    data_offset = (file_table + len(records) + 0x1FF) & ~0x1FF
    header = struct.pack(
        "<10Q",
        0x50,
        directory_bucket,
        4,
        directory_table,
        len(root),
        file_bucket,
        4,
        file_table,
        len(records),
        data_offset,
    )
    result = (
        header
        + struct.pack("<I", 0)
        + root
        + struct.pack("<I", 0 if files else 0xFFFFFFFF)
        + records
    )
    return result + bytes(data_offset - len(result)) + payload


def nca(sections, content_type, rights_managed=False):
    header = bytearray(0xC00)
    header[0x200:0x204] = b"NCA3"
    header[0x205] = content_type
    struct.pack_into("<Q", header, 0x210, TITLE_ID)
    struct.pack_into("<I", header, 0x21C, 0x06000000)
    if rights_managed:
        header[0x230:0x240] = RIGHTS_ID
    else:
        header[0x320:0x330] = encrypt(BODY_KEY, AREA_KEY, modes.ECB())
    payload = bytearray()
    for index, format_type, data in sections:
        start = 0xC00 + len(payload)
        padded = data + bytes(-len(data) % 0x200)
        end = start + len(padded)
        struct.pack_into("<II", header, 0x240 + index * 16, start // 0x200, end // 0x200)
        header[0x248 + index * 16] = 1
        fs = bytearray(0x200)
        struct.pack_into("<HBBB", fs, 0, 2, format_type, 1, 3)
        header[0x400 + index * 0x200 : 0x600 + index * 0x200] = fs
        header[0x280 + index * 32 : 0x2A0 + index * 32] = hashlib.sha256(fs).digest()
        payload.extend(encrypt(padded, BODY_KEY, modes.CTR((start // 16).to_bytes(16, "big"))))
    struct.pack_into("<Q", header, 0x208, 0xC00 + len(payload))
    encrypted = bytearray()
    for sector in range(6):
        block = bytes(header[sector * 0x200 : (sector + 1) * 0x200])
        # NCA header XTS uses big-endian data-unit indices
        encrypted.extend(encrypt(block, HEADER_KEY, modes.XTS(sector.to_bytes(16, "big"))))
    return bytes(encrypted + payload)


def common_ticket():
    data = bytearray(0x2C0)
    struct.pack_into(">I", data, 0, 0x10004)
    issuer = b"Root-Synthetic"
    data[0x140 : 0x140 + len(issuer)] = issuer
    data[0x180:0x190] = encrypt(BODY_KEY, TICKET_KEY, modes.ECB())
    data[0x280] = 2
    data[0x2A0:0x2B0] = RIGHTS_ID
    struct.pack_into("<I", data, 0x2B8, 0x2C0)
    return bytes(data)


def encrypted_package_files(version=0, patch=False, ticket=False):
    npdm = bytearray(0x80)
    npdm[:4] = b"META"
    npdm[0xC] = 4
    module = bytes(nso_fixture())
    code = partition(
        [("main", module), ("sdk", module), ("rtld", module), ("main.npdm", bytes(npdm))]
    )
    files = [("version.txt", f"synthetic version {version}\n".encode())]
    if not patch:
        files.append(("removed.txt", b"old content\n"))
    program = nca([(0, 1, code), (1, 0, romfs(files))], 0, rights_managed=ticket)
    nacp = bytearray(0x4000)
    display = f"test-{version}".encode()
    nacp[0x3060 : 0x3060 + len(display)] = display
    control = nca([(0, 0, romfs([("control.nacp", bytes(nacp))]))], 2)
    metadata = cnmt(
        [(1, 0, program), (3, 0, control)],
        title_id=TITLE_ID + (0x800 if patch else 0),
        version=version,
        patch=patch,
    )
    meta_nca = nca([(0, 1, partition([("Application.cnmt", metadata)]))], 1)
    result = [
        (content_name(meta_nca, meta=True), meta_nca),
        (content_name(program), program),
        (content_name(control), control),
    ]
    if ticket:
        result.append((RIGHTS_ID.hex() + ".tik", common_ticket()))
    return result
