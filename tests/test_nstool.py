from pathlib import Path
import json
import sys
import tempfile
import unittest

from nabbit_tools.nstool import Nstool
from nabbit_tools.package import ImportFailure


class NstoolTests(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)
        self.keys = self.root / "keys with spaces.keys"
        self.keys.write_text("synthetic key placeholder\n")
        self.helper = self.root / "backend with spaces.py"
        self.source = self.root / "name with spaces;no-shell.nca"
        self.source.write_bytes(b"synthetic")

    def backend(self, body, timeout=10):
        self.helper.write_text(body + "\n", encoding="utf-8")
        return Nstool([sys.executable, "-B", str(self.helper)], self.keys, self.root, timeout)

    def test_help_exit_one_and_exact_argument_boundaries(self):
        backend = self.backend("""import json, pathlib, sys
if '--help' in sys.argv:
    print('NSTool v1.9.2 (C) synthetic')
    raise SystemExit(1)
pathlib.Path('arguments.json').write_text(json.dumps(sys.argv[1:]))
""")
        base = self.root / "base with spaces.nca"
        ticket = self.root / "ticket with spaces.tik"
        target = self.root / "output with spaces"
        backend.extract(self.source, target, base=base, tickets=(ticket,))
        args = json.loads((self.root / "arguments.json").read_text())
        self.assertEqual(
            args,
            [
                "-k",
                str(self.keys),
                "-t",
                "nca",
                "--tik",
                str(ticket),
                "--basenca",
                str(base),
                "-x",
                str(target),
                str(self.source),
            ],
        )

    def test_tool_failures_and_private_output(self):
        for code, warning in (
            (1, "failure"),
            (0, "[WARNING] NCA Partition 1 not readable."),
            (0, "[WARNING] Failed to extract virtual path: /0"),
        ):
            backend = self.backend(f"""import sys
if '--help' in sys.argv:
    print('NSTool v1.9.2')
    raise SystemExit(1)
print('DO_NOT_LOG_THIS_KEY_VALUE')
print({warning!r})
raise SystemExit({code})""")
            target = self.root / f"failed-{code}-{len(warning)}"
            with self.assertRaises(ImportFailure) as error:
                backend.extract(self.source, target)
            self.assertNotIn("DO_NOT_LOG", str(error.exception))
            self.assertNotIn("DO_NOT_LOG", backend.log.read_text())

    def test_timeout_terminates_helper(self):
        backend = self.backend("import time\ntime.sleep(30)", timeout=0.1)
        with self.assertRaisesRegex(ImportFailure, "timed out"):
            backend.check_version()

    def test_version_mismatch(self):
        backend = self.backend("print('NSTool v0.0.0')")
        with self.assertRaisesRegex(ImportFailure, "1.9.2"):
            backend.check_version()


if __name__ == "__main__":
    unittest.main()
