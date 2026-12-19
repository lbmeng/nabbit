"""Durable preparation stages shared by the command-line worker and launcher."""

import ctypes
import hashlib
import json
import os
from pathlib import Path
import re
import tempfile
import time
import uuid

from .process import Cancelled, PreparationError, run_command

STATE_LIMIT = 1024 * 1024
STATES = {"running", "complete", "failed", "cancelled"}


def shared_reader(path):
    if os.name != "nt":
        return Path(path).open("rb")
    import msvcrt
    from ctypes import wintypes as w

    api = ctypes.WinDLL("kernel32", use_last_error=True)
    api.CreateFileW.argtypes = [
        w.LPCWSTR,
        w.DWORD,
        w.DWORD,
        ctypes.c_void_p,
        w.DWORD,
        w.DWORD,
        w.HANDLE,
    ]
    api.CreateFileW.restype = w.HANDLE
    api.CloseHandle.argtypes = [w.HANDLE]
    api.CloseHandle.restype = w.BOOL
    # Keep the old file readable while an atomic publisher replaces its name
    handle = api.CreateFileW(str(path), 0x80000000, 0x7, None, 3, 0x08000000, None)
    if handle == ctypes.c_void_p(-1).value:
        raise ctypes.WinError(ctypes.get_last_error())
    try:
        descriptor = msvcrt.open_osfhandle(handle, os.O_RDONLY | os.O_BINARY)
    except BaseException:
        api.CloseHandle(handle)
        raise
    return os.fdopen(descriptor, "rb")


def read_json(path, limit=STATE_LIMIT):
    with shared_reader(path) as stream:
        data = stream.read(limit + 1)
    if len(data) > limit:
        raise PreparationError("Preparation state exceeds its size limit")
    try:
        return json.loads(data.decode("utf-8"))
    except (ValueError, UnicodeError) as error:
        raise PreparationError("Preparation state is not valid UTF-8 JSON") from error


def atomic_json(path, value):
    path = Path(path)
    data = (
        json.dumps(value, ensure_ascii=False, allow_nan=False, indent=2, sort_keys=True) + "\n"
    ).encode("utf-8")
    if len(data) > STATE_LIMIT:
        raise PreparationError("Preparation state exceeds its size limit")
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = None
    try:
        with tempfile.NamedTemporaryFile(
            prefix=path.name + ".", suffix=".tmp", dir=path.parent, delete=False
        ) as stream:
            temporary = Path(stream.name)
            stream.write(data)
            stream.flush()
            os.fsync(stream.fileno())
        if os.name == "nt":
            from ctypes import wintypes as w

            api = ctypes.WinDLL("kernel32", use_last_error=True)
            api.MoveFileExW.argtypes = [w.LPCWSTR, w.LPCWSTR, w.DWORD]
            api.MoveFileExW.restype = w.BOOL
            for attempt in range(21):
                if api.MoveFileExW(str(temporary), str(path), 0x9):
                    break
                error = ctypes.get_last_error()
                if error not in (5, 32) or attempt == 20:
                    raise ctypes.WinError(error)
                time.sleep(0.01)
        else:
            os.replace(temporary, path)
            directory = os.open(path.parent, os.O_RDONLY)
            try:
                os.fsync(directory)
            finally:
                os.close(directory)
    finally:
        if temporary is not None:
            temporary.unlink(missing_ok=True)


def fingerprint(value):
    data = json.dumps(
        value, ensure_ascii=False, allow_nan=False, sort_keys=True, separators=(",", ":")
    ).encode("utf-8")
    return hashlib.sha256(data).hexdigest()


def file_digest(path, check_cancelled=lambda: None):
    path = Path(path)
    before = path.stat()
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        while block := stream.read(4 * 1024 * 1024):
            check_cancelled()
            digest.update(block)
    after = path.stat()
    if (before.st_size, before.st_mtime_ns, before.st_ino) != (
        after.st_size,
        after.st_mtime_ns,
        after.st_ino,
    ):
        raise PreparationError(f"Input changed while being read: {path.name}")
    return digest.hexdigest()


def installation_lock(root, busy="Another preparation or release operation owns this directory"):
    return exclusive_lock(Path(root).resolve() / "prepare.lock", busy)


def exclusive_lock(path, busy):
    path.parent.mkdir(parents=True, exist_ok=True)
    lock = path.open("a+b")
    try:
        if os.name == "nt":
            import msvcrt

            if not lock.seek(0, os.SEEK_END):
                lock.write(b"\0")
                lock.flush()
            lock.seek(0)
            msvcrt.locking(lock.fileno(), msvcrt.LK_NBLCK, 1)
        else:
            import fcntl

            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except OSError as error:
        lock.close()
        raise PreparationError(busy) from error
    return lock


class Task:
    def __init__(self, root, notify=lambda event: None):
        self.root = Path(root).resolve()
        self.notify = notify
        self.run_id = uuid.uuid4().hex
        self.state = None
        self.lock = None
        self.finished = False
        self.active_stage = None
        self.command_count = 0

    def __enter__(self):
        self.lock = installation_lock(self.root)
        try:
            try:
                state = read_json(self.root / "prepare.json")
            except FileNotFoundError:
                state = {"schema": 1, "stages": {}}
            if (
                not isinstance(state, dict)
                or type(state.get("schema")) is not int
                or state["schema"] != 1
                or not isinstance(state.get("stages"), dict)
            ):
                raise PreparationError("Unsupported preparation state schema")
            for name, stage in state["stages"].items():
                if (
                    not re.fullmatch(r"[a-z][a-z0-9_-]{0,63}", name)
                    or not isinstance(stage, dict)
                    or not isinstance(stage.get("status"), str)
                    or stage["status"] not in STATES
                    or not isinstance(stage.get("fingerprint"), str)
                    or not re.fullmatch(r"[0-9a-f]{64}", stage["fingerprint"])
                    or (stage["status"] == "complete" and not isinstance(stage.get("result"), dict))
                ):
                    raise PreparationError("Invalid preparation stage record")
                # Owning the installation lock proves a previous worker is
                # gone, even if this request never visits the same stage.
                if stage["status"] == "running":
                    stage.update(status="failed", error="Previous preparation was interrupted")
            self.state = state
            state.update(run_id=self.run_id, status="running", started=time.time())
            state.pop("error", None)
            state.pop("result", None)
            state.pop("completed", None)
            self._save()
            self.emit("task", status="running")
            return self
        except BaseException:
            self.lock.close()
            self.lock = None
            raise

    def __exit__(self, kind, error, traceback):
        missing_finish = error is None and not self.finished
        if missing_finish:
            error = PreparationError("Preparation ended without a completed result")
        try:
            if error is not None and not self.finished:
                status = (
                    "cancelled" if isinstance(error, (Cancelled, KeyboardInterrupt)) else "failed"
                )
                self.state.update(status=status, error=str(error)[:2048])
                if self.active_stage:
                    record = self.state["stages"][self.active_stage]
                    if record["status"] == "running":
                        record.update(status=status, error=str(error)[:2048])
                try:
                    self._save()
                    self.emit("task", status=status, message=str(error)[:2048])
                except Exception:
                    # Retain the original failure if storage or the UI is unavailable
                    pass
        finally:
            self.lock.close()
            self.lock = None
        if missing_finish:
            raise error
        return False

    def _save(self):
        atomic_json(self.root / "prepare.json", self.state)

    def emit(self, event_type, **fields):
        self.notify({"protocol": 1, "run_id": self.run_id, "type": event_type, **fields})

    def cancelled(self):
        try:
            request = read_json(self.root / "cancel.json", 1024)
        except FileNotFoundError:
            return False
        return isinstance(request, dict) and request.get("run_id") == self.run_id

    def check_cancelled(self):
        if self.cancelled():
            raise Cancelled("Preparation cancelled")

    def stage(self, name, identity, action, validate, *, reuse=True):
        if self.finished or not self.lock:
            raise PreparationError("Preparation task is not active")
        if not re.fullmatch(r"[a-z][a-z0-9_-]{0,63}", name):
            raise ValueError("Invalid stage name")
        self.check_cancelled()
        digest = fingerprint(identity)
        previous = self.state["stages"].get(name, {})
        if reuse and previous.get("status") == "complete" and previous.get("fingerprint") == digest:
            try:
                reusable = validate(previous["result"])
            except Cancelled:
                raise
            except (OSError, ValueError, KeyError, PreparationError):
                reusable = False
            self.check_cancelled()
            if reusable:
                self.emit("stage", stage=name, status="reused")
                return previous["result"]
        self.active_stage = name
        record = {"fingerprint": digest, "status": "running", "started": time.time()}
        self.state["stages"][name] = record
        self._save()
        self.emit("stage", stage=name, status="running")
        result = action()
        self.check_cancelled()
        if not isinstance(result, dict) or not validate(result):
            raise PreparationError(f"Stage {name} did not produce valid outputs")
        record.update(status="complete", completed=time.time(), result=result)
        self._save()
        self.active_stage = None
        self.emit("stage", stage=name, status="complete")
        return result

    def command(self, arguments, *, cwd, timeout=7200, env=None, poll=lambda: None):
        if not self.active_stage or not self.lock:
            raise PreparationError("Commands must run inside an active stage")
        directory = self.root / "logs"
        directory.mkdir(exist_ok=True)
        self.command_count += 1
        path = directory / f"{self.run_id}-{self.active_stage}-{self.command_count}.log"
        self.emit("log", stage=self.active_stage, path=str(path))
        with path.open("x", encoding="utf-8", newline="\n") as log:

            def output(text):
                log.write(text)
                log.flush()
                self.emit("output", stage=self.active_stage, text=text)

            run_command(
                arguments,
                cwd=cwd,
                output=output,
                cancelled=self.cancelled,
                timeout=timeout,
                env=env,
                poll=poll,
            )

    def finish(self, result, publish=lambda: None):
        self.check_cancelled()
        if self.active_stage or not self.lock or self.finished or not isinstance(result, dict):
            raise PreparationError("Cannot complete an inactive or unfinished preparation task")
        # Cancellation ends at the activation boundary after outputs have validated
        publish()
        self.state.update(status="complete", result=result, completed=time.time())
        self._save()
        self.finished = True
        self.emit("task", status="complete", result=result)
