"""Run a preparation command with bounded output and owned child processes."""

import codecs
import math
import os
from pathlib import Path
import queue
import signal
import subprocess
import sys
import threading
import time


class PreparationError(RuntimeError):
    pass


class Cancelled(PreparationError):
    pass


class CommandFailure(PreparationError):
    def __init__(self, code):
        self.returncode = code
        super().__init__(f"Preparation command exited with code {code}; see the stage log")


def run_command(
    command, *, cwd, output, cancelled=lambda: False, timeout=7200, env=None, poll=lambda: None
):
    """Deliver decoded output and stop the whole process tree on cancellation."""
    if not command or not math.isfinite(timeout) or timeout <= 0:
        raise ValueError("A command and finite positive timeout are required")
    if cancelled():
        raise Cancelled("Preparation cancelled")
    job = None
    if os.name == "nt":
        from .process_windows import WindowsJob

        job = WindowsJob()
    process = None
    reader = None
    stopping = threading.Event()
    blocks = queue.Queue(maxsize=32)
    group_closed = False

    def stop_group():
        nonlocal group_closed
        if group_closed:
            return
        group_closed = True
        if job:
            job.close()
        elif process is not None:
            try:
                os.killpg(process.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass

    def enqueue(block):
        while not stopping.is_set():
            try:
                blocks.put(block, timeout=0.05)
                return
            except queue.Full:
                pass

    def drain():
        try:
            while not stopping.is_set():
                block = process.stdout.read1(4096)
                if not block:
                    break
                enqueue(block)
        except OSError as error:
            enqueue(error)
        finally:
            enqueue(None)

    try:
        # The bootstrap waits for a byte before starting any command descendants
        process = subprocess.Popen(
            [sys.executable, "-B", str(Path(__file__).resolve()), *map(str, command)],
            cwd=cwd,
            env=env,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            shell=False,
            creationflags=subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0,
            start_new_session=os.name != "nt",
        )
        if job:
            job.attach(process)
        process.stdin.write(b"G")
        process.stdin.flush()
        if job:
            process.stdin.close()
        reader = threading.Thread(target=drain, daemon=True)
        reader.start()
        decoder = codecs.getincrementaldecoder("utf-8")("replace")
        deadline = time.monotonic() + timeout
        eof = False
        while not eof or process.poll() is None:
            if cancelled():
                raise Cancelled("Preparation cancelled")
            poll()
            if time.monotonic() >= deadline:
                raise PreparationError(f"Preparation command timed out after {timeout:g} seconds")
            if process.poll() is not None:
                stop_group()
            try:
                block = blocks.get(timeout=0.05)
            except queue.Empty:
                continue
            if block is None:
                eof = True
                text = decoder.decode(b"", final=True)
            elif isinstance(block, OSError):
                raise block
            else:
                text = decoder.decode(block)
            if text:
                output(text)
        if process.returncode:
            raise CommandFailure(process.returncode)
    finally:
        try:
            stop_group()
        finally:
            stopping.set()
            if process is not None:
                # An attach failure leaves only the gated bootstrap outside the job
                if process.poll() is None:
                    process.kill()
                process.wait(timeout=10)
                if process.stdin and not process.stdin.closed:
                    process.stdin.close()
                if reader:
                    reader.join(timeout=10)
                process.stdout.close()


def watch_owner():
    # Only the supervisor holds the write end. A killed worker cannot run
    # its finally block, but closing its descriptors still wakes this group.
    while os.read(0, 1):
        pass
    os.killpg(os.getpid(), signal.SIGKILL)


def bootstrap():
    if len(sys.argv) < 2 or sys.stdin.buffer.read(1) != b"G":
        return 125
    if os.name != "nt":
        if os.getsid(0) != os.getpid():
            return 125
        threading.Thread(target=watch_owner, daemon=True).start()
    return subprocess.call(
        sys.argv[1:],
        stdin=subprocess.DEVNULL,
        shell=False,
        creationflags=subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0,
    )


if __name__ == "__main__":
    raise SystemExit(bootstrap())
