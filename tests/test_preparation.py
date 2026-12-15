"""Exercise preparation restart, validation and publication boundaries."""

import os
from pathlib import Path
import subprocess
import sys
import tempfile
import threading
import time
import unittest

from nabbit_tools.preparation import Task, atomic_json, file_digest, read_json, shared_reader
from nabbit_tools.process import Cancelled, PreparationError


class PreparationTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(prefix="nabbit-preparation-")
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name) / "任务 空格"
        self.root.mkdir()
        self.calls = 0
        self.events = []

    def produce(self):
        self.calls += 1
        artifact = self.root / "artifact"
        artifact.write_text("complete data\n", encoding="utf-8")
        return {"sha256": file_digest(artifact)}

    def test_reader_allows_atomic_publication_without_changing_its_snapshot(self):
        path = self.root / "progress.json"
        atomic_json(path, {"ready": 1})
        before = path.read_bytes()
        errors, done = [], threading.Event()

        def publish():
            try:
                atomic_json(path, {"ready": 2})
            except Exception as error:
                errors.append(error)
            finally:
                done.set()

        with shared_reader(path) as reader:
            worker = threading.Thread(target=publish)
            worker.start()
            done.wait(0.05)
            self.assertEqual(reader.read(), before)
        worker.join(5)
        self.assertFalse(worker.is_alive())
        self.assertEqual(errors, [])
        self.assertEqual(read_json(path), {"ready": 2})

    def valid(self, result):
        return file_digest(self.root / "artifact") == result["sha256"]

    def prepare(self, identity):
        with Task(self.root, self.events.append) as task:
            result = task.stage("compile", identity, self.produce, self.valid)
            task.finish(result)

    def test_restart_reuses_only_matching_inputs_and_valid_outputs(self):
        self.prepare({"source": "first"})
        self.prepare({"source": "first"})
        self.assertEqual(self.calls, 1)
        self.assertTrue(any(event.get("status") == "reused" for event in self.events))
        (self.root / "artifact").write_text("corrupt", encoding="utf-8")
        self.prepare({"source": "first"})
        self.assertEqual(self.calls, 2)
        self.prepare({"source": "second"})
        self.assertEqual(self.calls, 3)
        self.assertEqual(read_json(self.root / "prepare.json")["status"], "complete")

    def test_failed_stage_cannot_be_reused(self):
        def fail():
            self.produce()
            raise PreparationError("simulated failure after writing output")

        with self.assertRaisesRegex(PreparationError, "simulated failure"):
            with Task(self.root) as task:
                task.stage("compile", "input", fail, self.valid)
        state = read_json(self.root / "prepare.json")
        self.assertEqual(state["status"], "failed")
        self.assertEqual(state["stages"]["compile"]["status"], "failed")
        self.prepare("input")
        self.assertEqual(self.calls, 2)

    def test_cancel_request_belongs_to_one_run(self):
        with self.assertRaises(Cancelled):
            with Task(self.root) as task:
                atomic_json(self.root / "cancel.json", {"run_id": task.run_id})
                task.stage("compile", "input", self.produce, self.valid)
        self.assertEqual(self.calls, 0)
        self.assertEqual(read_json(self.root / "prepare.json")["status"], "cancelled")
        self.prepare("input")
        self.assertEqual(self.calls, 1)

    def test_second_task_cannot_replace_the_running_journal(self):
        with Task(self.root) as task:
            before = (self.root / "prepare.json").read_bytes()
            with self.assertRaisesRegex(PreparationError, "owns this directory"):
                with Task(self.root):
                    self.fail("concurrent task acquired the directory")
            self.assertEqual((self.root / "prepare.json").read_bytes(), before)
            task.finish({})

    def test_cancelled_stage_is_retried_even_if_output_exists(self):
        with self.assertRaises(Cancelled):
            with Task(self.root) as task:

                def cancel_after_output():
                    result = self.produce()
                    atomic_json(self.root / "cancel.json", {"run_id": task.run_id})
                    return result

                task.stage("compile", "input", cancel_after_output, self.valid)
        state = read_json(self.root / "prepare.json")
        self.assertEqual(state["stages"]["compile"]["status"], "cancelled")
        self.prepare("input")
        self.assertEqual(self.calls, 2)

    def test_unknown_or_corrupt_journal_is_preserved(self):
        path = self.root / "prepare.json"
        for data in (
            b"not json",
            b'{"schema":2,"stages":{}}',
            b'{"schema":1,"stages":{"compile":{}}}',
            b'{"schema":1,"stages":{"compile":{"status":[]}}}',
        ):
            path.write_bytes(data)
            with self.assertRaises(PreparationError):
                with Task(self.root):
                    self.fail("invalid journal was accepted")
            self.assertEqual(path.read_bytes(), data)
        path.unlink()
        self.prepare("input")

    def test_interrupted_process_releases_lock_and_retries_stage(self):
        code = (
            "from pathlib import Path\nimport sys, time\n"
            "from nabbit_tools.preparation import Task\n"
            "root = Path(sys.argv[1])\n"
            "def wait():\n    (root / 'ready').touch()\n    time.sleep(60)\n"
            "with Task(root) as task:\n    task.stage('compile', 'input', wait, lambda _: True)\n"
        )
        process = subprocess.Popen(
            [sys.executable, "-B", "-c", code, str(self.root)],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            creationflags=subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0,
        )
        try:
            deadline = time.monotonic() + 5
            while not (self.root / "ready").exists():
                if process.poll() is not None or time.monotonic() > deadline:
                    self.fail("child did not reach the running stage")
                time.sleep(0.02)
        finally:
            if process.poll() is None:
                process.kill()
            process.communicate(timeout=5)
        self.assertEqual(
            read_json(self.root / "prepare.json")["stages"]["compile"]["status"], "running"
        )
        # The retry may be cancelled or take a different path before reaching
        # the interrupted stage. Its old worker no longer owns the lock.
        with self.assertRaises(Cancelled):
            with Task(self.root):
                raise Cancelled("cancel before compiling")
        state = read_json(self.root / "prepare.json")
        self.assertEqual(state["status"], "cancelled")
        self.assertEqual(state["stages"]["compile"]["status"], "failed")
        self.assertIn("interrupted", state["stages"]["compile"]["error"])
        self.prepare("input")
        self.assertEqual(self.calls, 1)

    def test_stage_command_records_output_and_finishes(self):
        with Task(self.root, self.events.append) as task:

            def action():
                task.command([sys.executable, "-c", "print('compiler progress')"], cwd=self.root)
                return self.produce()

            task.finish(task.stage("compile", "input", action, self.valid))
        logs = list((self.root / "logs").glob("*.log"))
        self.assertEqual(len(logs), 1)
        self.assertIn("compiler progress", logs[0].read_text(encoding="utf-8"))
        self.assertTrue(any(event["type"] == "output" for event in self.events))

    def test_unfinished_context_is_not_success(self):
        with self.assertRaisesRegex(PreparationError, "completed result"):
            with Task(self.root):
                pass
        self.assertEqual(read_json(self.root / "prepare.json")["status"], "failed")

    def test_cancellation_after_activation_does_not_undo_success(self):
        with Task(self.root) as task:

            def activate():
                atomic_json(self.root / "current.json", {"release": "ready"})
                atomic_json(self.root / "cancel.json", {"run_id": task.run_id})

            task.finish({"release": "ready"}, publish=activate)
        self.assertEqual(read_json(self.root / "prepare.json")["status"], "complete")
        self.assertEqual(read_json(self.root / "current.json"), {"release": "ready"})

    def test_invalid_new_json_does_not_replace_a_valid_file(self):
        path = self.root / "current.json"
        atomic_json(path, {"path": "旧版本"})
        before = path.read_bytes()
        with self.assertRaises(ValueError):
            atomic_json(path, {"invalid": float("nan")})
        self.assertEqual(path.read_bytes(), before)
        self.assertTrue(before.endswith(b"\n"))
        self.assertFalse(list(self.root.glob("*.tmp")))


if __name__ == "__main__":
    unittest.main()
