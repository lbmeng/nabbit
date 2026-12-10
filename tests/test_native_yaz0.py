import ctypes
from pathlib import Path
import random
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from nabbit_tools.archive import decode_yaz0, use_yaz0_library
from nabbit_tools.nso import FormatError
from test_archive import yaz0

LIBRARY_PATH = Path(sys.argv.pop(1)).resolve()
LIBRARY = ctypes.CDLL(str(LIBRARY_PATH))
DECODE = LIBRARY.nabbit_decode_yaz0
DECODE.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_void_p, ctypes.c_size_t]
DECODE.restype = ctypes.c_int


class NativeYaz0Tests(unittest.TestCase):
    def compare(self, data, size):
        source = ctypes.create_string_buffer(bytes(data))
        output = ctypes.create_string_buffer(size + 16)
        ctypes.memset(output, 0xCD, size + 16)
        ok = DECODE(source, len(data), output, size)
        self.assertEqual(output.raw[size:], b"\xcd" * 16)
        try:
            expected = decode_yaz0(data, limit=1024)
        except FormatError:
            self.assertEqual(ok, 0)
        else:
            self.assertEqual(ok, 1)
            self.assertEqual(output.raw[:size], expected)

    def test_matches_literals_back_references_and_empty_output(self):
        for size, payload in ((9, b"\xe0abc\x40\x02"), (274, b"\x80a\0\0\xff"), (0, b"")):
            data = yaz0(size, payload)
            self.compare(data, size)
            for length in range(len(data)):
                self.compare(data[:length], size)

    def test_bounded_malformed_streams(self):
        randomizer = random.Random(20261212)
        for _ in range(1000):
            size = randomizer.randrange(128)
            payload = randomizer.randbytes(randomizer.randrange(80))
            self.compare(yaz0(size, payload), size)

    def test_native_wrapper(self):
        import nabbit_tools.archive as archive

        try:
            use_yaz0_library(LIBRARY_PATH)
            self.assertEqual(decode_yaz0(yaz0(9, b"\xe0abc\x40\x02")), b"abcabcabc")
            with self.assertRaises(FormatError):
                decode_yaz0(yaz0(2, b"\0\x10\0"))
            self.assertEqual(decode_yaz0(yaz0(0, b"")), b"")
        finally:
            archive._native_decoder = None


if __name__ == "__main__":
    unittest.main()
