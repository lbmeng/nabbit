"""Check preparation output, failure handling and cancellation of descendants."""

import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time
import unittest
from unittest.mock import ANY, Mock, call, patch

from nabbit_tools.preparation import exclusive_lock
from nabbit_tools.process import Cancelled, CommandFailure, PreparationError, run_command
from nabbit_tools.process_windows import WindowsJob


class WindowsJobTests(unittest.TestCase):
    def setUp(self):
        self.api = Mock()
        self.api.CreateJobObjectW.return_value = 1
        with patch("ctypes.WinDLL", return_value=self.api, create=True):
            self.job = WindowsJob()
        self.api.OpenProcess.side_effect = lambda access, inherit, pid: pid + 100
        self.api.WaitForSingleObject.return_value = 0

        def query(job, kind, buffer, size, returned):
            if kind == 3:  # JobObjectBasicProcessIdList
                ids = next(self.snapshots)
                members = buffer._obj
                members.assigned = len(ids)
                members.count = min(len(members.ids), len(ids))
                members.ids[: members.count] = ids[: members.count]
            return True

        def check_member(handle, job, member):
            member._obj.value = handle != 102
            return True

        self.api.QueryInformationJobObject.side_effect = query
        self.api.IsProcessInJob.side_effect = check_member

    def test_wait_for_every_child_even_after_it_leaves_the_job_list(self):
        # One PID was reused outside the job and one child started during shutdown
        self.snapshots = iter([[1, 2], [3], []])
        self.job.close()
        self.assertEqual(self.api.TerminateProcess.call_args_list, [call(101, 1), call(103, 1)])
        self.assertEqual(
            self.api.WaitForSingleObject.call_args_list, [call(101, ANY), call(103, ANY)]
        )
        self.assertCountEqual(
            self.api.CloseHandle.call_args_list, [call(101), call(102), call(103), call(1)]
        )

    def test_grow_the_process_list_before_stopping_a_large_job(self):
        children = list(range(10, 34))
        self.snapshots = iter([children, children, []])
        self.job.close()
        self.assertEqual(self.api.WaitForSingleObject.call_count, len(children))

    def test_timeout_closes_all_process_and_job_handles(self):
        self.snapshots = iter([[1, 3], []])
        self.api.WaitForSingleObject.return_value = 258  # WAIT_TIMEOUT
        with self.assertRaisesRegex(PreparationError, "terminating"):
            self.job.close()
        self.job.close()
        self.assertCountEqual(self.api.CloseHandle.call_args_list, [call(101), call(103), call(1)])


class ProcessTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(prefix="nabbit-process-")
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name) / "命令 空格"
        self.root.mkdir()

    def run_python(self, code, **options):
        output = []
        run_command(
            [sys.executable, "-u", "-c", code],
            cwd=self.root,
            output=options.pop("output", output.append),
            timeout=options.pop("timeout", 10),
            **options,
        )
        return "".join(output)

    def test_output_is_drained_and_utf8_sequences_cross_chunk_boundaries(self):
        text = self.run_python(
            "import os; os.write(1, b'x' * 300000); "
            "os.write(1, bytes([0xe4])); os.write(1, bytes([0xb8, 0xad]))"
        )
        self.assertEqual(text, "x" * 300000 + "中")

    def test_command_arguments_do_not_go_through_a_shell(self):
        argument = 'space & quote " $(literal) 中文'
        output = []
        run_command(
            [sys.executable, "-c", "import sys; print(sys.argv[1])", argument],
            cwd=self.root,
            output=output.append,
            env=dict(os.environ, PYTHONIOENCODING="utf-8"),
        )
        self.assertEqual("".join(output).strip(), argument)

    def test_exit_code_is_reported_after_output(self):
        output = []
        with self.assertRaises(CommandFailure) as result:
            self.run_python("print('failure detail'); raise SystemExit(7)", output=output.append)
        self.assertEqual(result.exception.returncode, 7)
        self.assertIn("failure detail", "".join(output))

    @unittest.skipUnless(os.name == "nt", "Windows GUI interpreter")
    def test_gui_bootstrap_does_not_open_a_console(self):
        pythonw = Path(sys.executable).with_name("pythonw.exe")
        self.assertTrue(pythonw.is_file())
        code = (
            "import ctypes; from ctypes import wintypes as w; "
            "k=ctypes.WinDLL('kernel32'); u=ctypes.WinDLL('user32'); "
            "k.GetConsoleWindow.restype=w.HWND; u.IsWindowVisible.argtypes=[w.HWND]; "
            "print(int(bool(u.IsWindowVisible(k.GetConsoleWindow()))))"
        )
        command = [sys.executable, "-c", code]
        output = []
        with patch("nabbit_tools.process.sys.executable", str(pythonw)):
            run_command(command, cwd=self.root, output=output.append)
        self.assertEqual("".join(output).strip(), "0")

    @unittest.skipUnless(sys.platform == "linux", "Linux process sessions")
    def test_preparation_starts_in_a_private_session(self):
        output = self.run_python(
            "import os; print(os.getsid(0), os.getpgrp(), int(any(os.isatty(i) for i in range(3))))"
        )
        session, group, terminal = map(int, output.split())
        self.assertNotEqual(session, os.getsid(0))
        self.assertEqual(session, group)
        self.assertEqual(terminal, 0)

    def test_timeout(self):
        start = time.monotonic()
        with self.assertRaisesRegex(PreparationError, "timed out"):
            self.run_python("import time; time.sleep(60)", timeout=0.2)
        self.assertLess(time.monotonic() - start, 5)

    def test_cancel_before_launch(self):
        with self.assertRaises(Cancelled):
            self.run_python(
                "from pathlib import Path; Path('unexpected').touch()", cancelled=lambda: True
            )
        self.assertFalse((self.root / "unexpected").exists())

    def test_silent_child_progress_can_be_polled(self):
        calls = []
        self.run_python("import time; time.sleep(0.2)", poll=lambda: calls.append(time.monotonic()))
        self.assertGreaterEqual(len(calls), 2)

    def test_poll_failure_stops_a_silent_child(self):
        def fail():
            if (self.root / "started").exists():
                raise RuntimeError("invalid progress")

        with self.assertRaisesRegex(RuntimeError, "invalid progress"):
            self.run_python(
                "from pathlib import Path; Path('started').touch(); import time; time.sleep(60)",
                poll=fail,
            )

    def write_background_child(self):
        child = self.root / "child.py"
        child.write_text(
            "import time\nfrom pathlib import Path\n"
            "from nabbit_tools.preparation import exclusive_lock\n"
            "with exclusive_lock(Path('child.lock'), 'busy'):\n"
            "    Path('ready').touch()\n"
            "    time.sleep(60)\n",
            encoding="utf-8",
        )

    def assert_child_stopped(self):
        # The OS releases the lock on exit, even when shutdown is asynchronous
        self.assertTrue((self.root / "ready").is_file())
        deadline = time.monotonic() + 5
        while True:
            try:
                exclusive_lock(self.root / "child.lock", "background child still running").close()
                if os.name == "nt":
                    # The job can release the child's lock before the bootstrap closes its cwd
                    self.root.rename(self.root.with_name("released"))
                return
            except (PreparationError, PermissionError):
                if time.monotonic() >= deadline:
                    raise
                time.sleep(0.01)

    def test_cancel_stops_grandchildren(self):
        self.write_background_child()
        code = (
            "import subprocess, sys, time; "
            "subprocess.Popen([sys.executable, 'child.py']); time.sleep(60)"
        )
        with self.assertRaises(Cancelled):
            self.run_python(code, cancelled=lambda: (self.root / "ready").exists())
        self.assert_child_stopped()

    def test_command_exit_does_not_leave_background_children(self):
        self.write_background_child()
        self.run_python(
            "import subprocess, sys, time\nfrom pathlib import Path\n"
            "child = subprocess.Popen([sys.executable, 'child.py'])\n"
            "while child.poll() is None and not Path('ready').exists():\n"
            "    time.sleep(0.01)\n"
        )
        self.assert_child_stopped()

    @unittest.skipUnless(os.name == "nt" or sys.platform == "linux", "Worker lifetime tracking")
    def test_killing_worker_also_stops_its_command(self):
        self.write_background_child()
        worker = (
            "from nabbit_tools.process import run_command; import sys; "
            "run_command([sys.executable, 'child.py'], cwd='.', output=print)"
        )
        process = subprocess.Popen([sys.executable, "-B", "-c", worker], cwd=self.root)
        try:
            deadline = time.monotonic() + 5
            while not (self.root / "ready").exists():
                if process.poll() is not None or time.monotonic() >= deadline:
                    self.fail("worker did not start the command")
                time.sleep(0.01)
        finally:
            process.kill()
            process.wait(timeout=5)
        self.assert_child_stopped()

    def test_output_consumer_failure_stops_command(self):
        def reject(text):
            raise RuntimeError("closed progress receiver")

        with self.assertRaisesRegex(RuntimeError, "closed progress receiver"):
            self.run_python(
                "import time; print('ready', flush=True); time.sleep(60)", output=reject
            )

    def test_unreleased_bootstrap_cannot_start_a_command(self):
        import nabbit_tools.process as module

        command = [
            sys.executable,
            "-B",
            str(Path(module.__file__).resolve()),
            sys.executable,
            "-c",
            "from pathlib import Path; Path('unexpected').touch()",
        ]
        result = subprocess.run(command, input=b"", cwd=self.root, capture_output=True, timeout=5)
        self.assertEqual(result.returncode, 125)
        self.assertFalse((self.root / "unexpected").exists())

    def test_consumer_failure_stops_nested_children(self):
        def reject(text):
            raise RuntimeError("closed progress receiver")

        # Windows holds the working directory open. On Linux a lock lets us
        # observe the same child's exit even after its parent has gone.
        child = "import time; print('ready', flush=True); time.sleep(60)"
        if os.name != "nt":
            import fcntl

            child = (
                "import fcntl; lock = open('running.lock', 'w'); "
                "fcntl.flock(lock, fcntl.LOCK_EX); " + child
            )
        code = (
            "import subprocess, sys, time; "
            f"subprocess.Popen([sys.executable, '-u', '-c', {child!r}], cwd='child-directory'); "
            "time.sleep(60)"
        )
        for _ in range(8):
            directory = self.root / "child-directory"
            directory.mkdir()
            with self.assertRaisesRegex(RuntimeError, "closed progress receiver"):
                self.run_python(code, output=reject)
            if os.name != "nt":
                marker = directory / "running.lock"
                with marker.open("rb") as lock:
                    deadline = time.monotonic() + 5
                    while True:
                        try:
                            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
                            break
                        except BlockingIOError:
                            if time.monotonic() >= deadline:
                                self.fail("consumer failure left the child running")
                            time.sleep(0.01)
                marker.unlink()
            directory.rmdir()


if __name__ == "__main__":
    unittest.main()
