"""Exercise CI checks with synthetic CTest and native dependency reports."""

import unittest
from xml.etree import ElementTree

from check_probes import PROBES, verify
from check_launcher_imports import verify_imports


class ProbeTests(unittest.TestCase):
    def setUp(self):
        self.report = ElementTree.Element("testsuite")
        for name, markers in PROBES.items():
            case = ElementTree.SubElement(self.report, "testcase", name=name, status="run")
            ElementTree.SubElement(case, "system-out").text = "\n".join(
                marker + "OK" for marker in markers
            )

    def test_require_each_result_in_its_own_test(self):
        self.assertEqual(len(verify(self.report, PROBES)), sum(map(len, PROBES.values())))
        unrelated = ElementTree.SubElement(self.report, "testcase", name="unrelated", status="run")
        other = ElementTree.SubElement(unrelated, "system-out")
        for case in self.report.findall("testcase")[:-1]:
            output = case.find("system-out")
            lines = output.text.splitlines()
            other.text = output.text
            for i, line in enumerate(lines):
                with self.subTest(marker=line):
                    output.text = "\n".join(lines[:i] + lines[i + 1 :])
                    with self.assertRaisesRegex(ValueError, case.get("name")):
                        verify(self.report, PROBES)
            output.text = "\n".join(lines)

    def test_missing_skipped_and_failed_tests(self):
        case = self.report.find("testcase")
        name = case.get("name")
        reported = case.find("system-out")
        reported.text += "\nNumeric probe skipped"
        with self.assertRaisesRegex(ValueError, name):
            verify(self.report, PROBES)
        reported.text = reported.text.split("\nNumeric probe")[0]
        self.report.remove(case)
        with self.assertRaisesRegex(ValueError, name):
            verify(self.report, PROBES)
        self.report.append(case)
        duplicate = ElementTree.SubElement(self.report, "testcase", name=name, status="run")
        with self.assertRaisesRegex(ValueError, name):
            verify(self.report, PROBES)
        self.report.remove(duplicate)
        case.set("status", "notrun")
        with self.assertRaisesRegex(ValueError, name):
            verify(self.report, PROBES)
        case.set("status", "run")
        for tag in ("failure", "skipped", "error"):
            node = ElementTree.SubElement(case, tag)
            with self.assertRaisesRegex(ValueError, name):
                verify(self.report, PROBES)
            case.remove(node)


class LauncherImportTests(unittest.TestCase):
    def test_system_dlls_and_api_sets(self):
        report = "Import {\n  Name: KERNEL32.dll\n}\nImport {\n  Name: api-ms-win-crt-time-l1-1-0.dll\n}\n"
        self.assertEqual(verify_imports(report), ["api-ms-win-crt-time-l1-1-0.dll", "kernel32.dll"])
        for dll in (
            "libc++.dll",
            "SDL3.dll",
            "libcrypto-3-x64.dll",
            "libunwind.dll",
            "extra runtime.dll",
        ):
            with self.subTest(dll=dll), self.assertRaisesRegex(ValueError, "Unexpected"):
                verify_imports(report + f"Import {{\n  Name: {dll}\n}}\n")

    def test_empty_report_is_not_a_static_executable(self):
        with self.assertRaisesRegex(ValueError, "No PE imports"):
            verify_imports("File: launcher.exe\nFormat: COFF-x86-64\n")


if __name__ == "__main__":
    unittest.main()
