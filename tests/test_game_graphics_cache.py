from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

EXECUTABLE = str(Path(sys.argv.pop(1)).resolve())


class GraphicsCacheTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name) / "缓存 cache"
        self.root.mkdir()

    def run_mode(self, mode, expected=0):
        result = subprocess.run([EXECUTABLE, mode], cwd=self.root, capture_output=True, timeout=5)
        self.assertEqual(result.returncode, expected, result.stderr)

    def test_unicode_path_and_atomic_replacement_failure(self):
        self.run_mode("roundtrip")
        self.run_mode("read")
        self.assertEqual(list((self.root / "cache").glob("*.tmp")), [])
        self.assertFalse((self.root / "escape").exists())

    def test_corrupt_and_truncated_cache_is_rejected(self):
        self.run_mode("roundtrip")
        path = self.root / "cache/test.bin"
        good = path.read_bytes()
        damaged = bytearray(good)
        damaged[-1] ^= 1
        for encoded in (good[:8], good[:-1], damaged, good + b"tail"):
            path.write_bytes(encoded)
            self.run_mode("read", 2)
        self.run_mode("roundtrip")

    def test_only_one_process_can_publish_caches(self):
        self.run_mode("roundtrip")
        holder = subprocess.Popen([EXECUTABLE, "hold"], cwd=self.root, stdout=subprocess.PIPE)
        try:
            self.assertEqual(holder.stdout.readline().rstrip(), b"ready")
            self.run_mode("readonly")
            self.run_mode("read")
        finally:
            holder.kill()
            holder.wait(timeout=5)
            holder.stdout.close()
        self.run_mode("roundtrip")

    def test_unavailable_directory_does_not_enable_writes(self):
        (self.root / "cache").write_bytes(b"not a directory")
        self.run_mode("readonly")


if __name__ == "__main__":
    unittest.main()
