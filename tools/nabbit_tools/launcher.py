"""Launcher configuration, task execution and verified game startup."""

import ctypes
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import threading
import time
import uuid

from .i18n import tr
from .preparation import atomic_json, read_json
from .process import Cancelled, CommandFailure, PreparationError, run_command


def user_directory():
    explicit = os.environ.get("NABBIT_USER_DIR")
    if explicit:
        return Path(explicit).resolve()
    local = os.environ.get("LOCALAPPDATA")
    if not local:
        raise PreparationError(tr("no_local_app_data"))
    return Path(local).resolve() / "Nabbit"


class Settings:
    def __init__(self, bundle):
        path = bundle.verify_file("runtime/nabbit-config.dll")
        self.api = ctypes.CDLL(str(path), use_last_error=True)
        self.api.nabbit_setting_get.argtypes = [ctypes.c_char_p, ctypes.c_void_p, ctypes.c_size_t]
        self.api.nabbit_setting_get.restype = ctypes.c_bool
        self.api.nabbit_setting_set.argtypes = [ctypes.c_char_p, ctypes.c_char_p]
        self.api.nabbit_setting_set.restype = ctypes.c_bool

    def get(self, key, default=""):
        value = ctypes.create_string_buffer(1024)
        if self.api.nabbit_setting_get(key.encode("ascii"), value, len(value)):
            return value.value.decode("utf-8")
        error = ctypes.get_last_error()
        if error == 1168:
            return default
        raise ctypes.WinError(error)

    def set(self, key, value):
        if not self.api.nabbit_setting_set(key.encode("ascii"), value.encode("utf-8")):
            raise ctypes.WinError(ctypes.get_last_error())


def installed_release(workspace, verify=False, check=lambda: None):
    from prepare_game import product_inventory

    workspace = Path(workspace).resolve()
    result = read_json(workspace / "current-build.json")
    if (
        not isinstance(result, dict)
        or type(result.get("schema")) is not int
        or result["schema"] != 1
        or result.get("graphics_prepared") is not True
        or not isinstance(result.get("files"), dict)
        or not isinstance(result.get("graphics"), dict)
        or not isinstance(result.get("directory"), str)
    ):
        raise PreparationError(tr("incomplete_release"))
    # Both fields of a legacy pointer must describe the same installation
    recorded = Path(result["directory"])
    base = recorded.parent.parent if recorded.is_absolute() else Path()
    if (
        not recorded.name
        or recorded.name in (".", "..")
        or ":" in recorded.name
        or "\\" in recorded.name
        or ".." in recorded.parts
        or recorded.parent != base / "releases"
        or result["graphics"].get("runtime") != str(base / "runtime")
    ):
        raise PreparationError(tr("release_outside"))
    directory = workspace / "releases" / recorded.name
    runtime = workspace / "runtime"
    if directory.resolve() != directory or runtime.resolve() != runtime or not runtime.is_dir():
        raise PreparationError(tr("release_outside"))
    result = dict(
        result, directory=str(directory), graphics=dict(result["graphics"], runtime=str(runtime))
    )
    check()

    class Verification:
        check_cancelled = staticmethod(check)
        emit = staticmethod(lambda *args, **kwargs: None)

    if verify and product_inventory(directory, Verification()) != result["files"]:
        raise PreparationError(tr("release_damaged"))
    if not (directory / "nabbit-game.exe").is_file():
        raise PreparationError(tr("missing_program"))
    return result


def start_game(workspace):
    release = installed_release(workspace, verify=True)
    environment = dict(os.environ, NABBIT_USER_DIR=str(user_directory()))
    return subprocess.Popen(
        [str(Path(release["directory"]) / "nabbit-game.exe")],
        cwd=release["graphics"]["runtime"],
        env=environment,
        creationflags=subprocess.CREATE_NO_WINDOW,
    )


def check_space(workspace, request):
    existing = Path(workspace).resolve()
    while not existing.exists():
        existing = existing.parent
    required = (16 if request.get("game") else 24) * 1024**3
    free = shutil.disk_usage(existing).free
    if free < required:
        raise PreparationError(
            tr("space_required", required=required // 1024**3, free=free / 1024**3)
        )


class PrepareJob:
    def __init__(self, bundle, workspace, request, notify):
        self.bundle = bundle
        self.workspace = Path(workspace).resolve()
        self.request = request
        self.notify = notify
        self.cancel_event = threading.Event()
        self.run_id = None
        self.cancel_started = None
        self.cancel_sent = False

    def cancel(self):
        self.cancel_event.set()

    def check(self):
        if self.cancel_event.is_set():
            raise Cancelled(tr("preparation_cancelled"))

    def run(self):
        try:
            self.notify({"type": "stage", "stage": "check-package", "status": "running"})
            self.bundle.verify(
                self.check,
                lambda current, total: self.notify(
                    {
                        "type": "progress",
                        "operation": "check-package",
                        "completed": current,
                        "total": total,
                    }
                ),
            )
            if self.workspace == self.bundle.root or self.workspace.is_relative_to(
                self.bundle.root
            ):
                raise PreparationError(tr("outside_package"))
            check_space(self.workspace, self.request)
            self.workspace.mkdir(parents=True, exist_ok=True)
            request_path = self.workspace / ("request-" + uuid.uuid4().hex + ".json")
            atomic_json(request_path, self.request)
            pending = ""
            complete = False

            def output(text):
                nonlocal pending, complete
                pending += text
                if len(pending) > 1024 * 1024:
                    raise PreparationError(tr("event_too_large"))
                while "\n" in pending:
                    line, pending = pending.split("\n", 1)
                    if not line.strip():
                        continue
                    try:
                        event = json.loads(line)
                    except ValueError as error:
                        raise PreparationError(tr("invalid_progress")) from error
                    if (
                        not isinstance(event, dict)
                        or type(event.get("protocol")) is not int
                        or event["protocol"] != 1
                    ):
                        raise PreparationError(tr("unsupported_protocol"))
                    if event.get("run_id"):
                        if not re.fullmatch(r"[0-9a-f]{32}", str(event["run_id"])):
                            raise PreparationError(tr("invalid_task"))
                        if self.run_id and self.run_id != event["run_id"]:
                            raise PreparationError(tr("changed_task"))
                        self.run_id = event["run_id"]
                    if event.get("type") == "task" and event.get("status") == "complete":
                        complete = True
                    self.notify(event)

            def cancelled():
                if not self.cancel_event.is_set():
                    return False
                if self.cancel_started is None:
                    self.cancel_started = time.monotonic()
                if self.run_id:
                    if not self.cancel_sent:
                        atomic_json(self.workspace / "cancel.json", {"run_id": self.run_id})
                        self.cancel_sent = True
                    return time.monotonic() - self.cancel_started > 10
                return True

            environment = dict(os.environ, PYTHONDONTWRITEBYTECODE="1", PYTHONNOUSERSITE="1")
            environment.pop("PYTHONHOME", None)
            environment.pop("PYTHONPATH", None)
            run_command(
                [
                    self.bundle.paths["python"],
                    "-B",
                    self.bundle.paths["worker"],
                    "--request",
                    request_path,
                    "--workspace",
                    self.workspace,
                ],
                cwd=self.bundle.paths["source_root"],
                env=environment,
                output=output,
                cancelled=cancelled,
                timeout=4 * 3600,
            )
            if pending.strip():
                raise PreparationError(tr("incomplete_event"))
            if not complete:
                raise PreparationError(tr("unfinished_install"))
            installed_release(self.workspace)
            self.notify({"type": "finished", "status": "complete"})
        except (Cancelled, CommandFailure) as error:
            self.notify(
                {
                    "type": "finished",
                    "status": "cancelled"
                    if isinstance(error, Cancelled) or error.returncode == 130
                    else "failed",
                    "message": str(error),
                }
            )
        except Exception as error:
            self.notify({"type": "finished", "status": "failed", "message": str(error)})
