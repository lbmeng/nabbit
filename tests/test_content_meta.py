import hashlib
import struct
import unittest

from import_fixtures import cnmt
from nabbit_tools.content_meta import (
    NABBIT_TITLE_ID,
    PROGRAM,
    parse_cnmt,
    select_base,
    select_patch,
)
from nabbit_tools.package import ImportFailure


class ContentMetaTests(unittest.TestCase):
    def base(self, **options):
        return parse_cnmt(cnmt([(PROGRAM, 0, b"program")], **options))

    def patch(self, version=65536, **options):
        return self.base(title_id=NABBIT_TITLE_ID + 0x800, version=version, patch=True, **options)

    def test_program_selection_uses_content_type_and_index(self):
        meta = parse_cnmt(
            cnmt(
                [
                    (2, 0, b"large unrelated data" * 100),
                    (PROGRAM, 1, b"secondary"),
                    (PROGRAM, 0, b"primary"),
                ]
            )
        )
        self.assertEqual(meta.content(PROGRAM).digest, hashlib.sha256(b"primary").hexdigest())
        self.assertIsNone(meta.content(3))

    def test_select_base_requires_one_matching_title(self):
        base = self.base()
        self.assertEqual(select_base([self.base(title_id=1), base], NABBIT_TITLE_ID), base)
        for records in ([], [self.patch()], [base, base]):
            with self.assertRaises(ImportFailure):
                select_base(records, NABBIT_TITLE_ID)

    def test_newest_compatible_patch_and_base_relationship(self):
        base, older, newest = self.base(), self.patch(), self.patch(131072)
        self.assertEqual(select_patch([older, newest], base, True), newest)
        self.assertIsNone(select_patch([], base, False))
        with self.assertRaisesRegex(ImportFailure, "matching"):
            select_patch([self.patch(related=0x1234)], base, True)
        with self.assertRaisesRegex(ImportFailure, "multiple"):
            select_patch([newest, newest], base, True)
        with self.assertRaisesRegex(ImportFailure, "newer"):
            select_patch([older], self.base(version=65536), True)

    def test_wrong_patch_id_is_not_a_match(self):
        base = self.base(related=0x1234)
        with self.assertRaisesRegex(ImportFailure, "matching"):
            select_patch([self.patch()], base, True)

    def test_missing_program_and_duplicate_slots(self):
        with self.assertRaisesRegex(ImportFailure, "Program"):
            select_base([parse_cnmt(cnmt([(3, 0, b"control")]))], NABBIT_TITLE_ID)
        with self.assertRaisesRegex(ImportFailure, "ambiguous"):
            parse_cnmt(cnmt([(PROGRAM, 0, b"one"), (PROGRAM, 0, b"two")]))

    def test_production_digest_is_preserved_without_self_hashing(self):
        original = cnmt([(PROGRAM, 0, b"program")])
        development_digest = bytes(range(32))
        self.assertNotEqual(hashlib.sha256(original[:-32]).digest(), development_digest)
        meta = parse_cnmt(original[:-32] + development_digest)
        self.assertEqual(meta.digest, development_digest.hex())
        self.assertEqual(meta.content(PROGRAM).digest, hashlib.sha256(b"program").hexdigest())

    def test_lengths_and_fragment_updates(self):
        original = cnmt([(PROGRAM, 0, b"program")])
        for raw in (original[:15], original[:-1], original + b"x", original[:-32]):
            with self.subTest(length=len(raw)), self.assertRaises(ImportFailure):
                parse_cnmt(raw)
        raw = bytearray(original)
        raw[0x16] = 1
        with self.assertRaisesRegex(ImportFailure, "fragment"):
            parse_cnmt(raw)
        raw = bytearray(original)
        struct.pack_into("<H", raw, 0x10, 0xFFFF)
        with self.assertRaisesRegex(ImportFailure, "lengths"):
            parse_cnmt(raw)


if __name__ == "__main__":
    unittest.main()
