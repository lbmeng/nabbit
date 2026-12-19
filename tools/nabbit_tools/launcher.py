"""Launcher configuration, task execution and verified game startup."""

import ctypes
import errno
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import threading
import time
import uuid

from .host import CONFIG_LIBRARY, GAME
from .i18n import tr
from .preparation import atomic_json, exclusive_lock, installation_lock, read_json
from .process import Cancelled, CommandFailure, PreparationError, run_command
from .releases import recover_activation, release_record


def user_directory():
    explicit = os.environ.get("NABBIT_USER_DIR")
    if explicit:
        return Path(explicit).resolve()
    if os.name != "nt":
        data = Path(os.environ.get("XDG_DATA_HOME", ""))
        return (data if data.is_absolute() else Path.home() / ".local/share") / "Nabbit"
    local = os.environ.get("LOCALAPPDATA")
    if not local:
        raise PreparationError(tr("no_local_app_data"))
    return Path(local).resolve() / "Nabbit"


def launcher_lock():
    return exclusive_lock(user_directory() / "launcher.lock", tr("already_running"))


def open_path(path):
    if os.name == "nt":
        os.startfile(path)
    else:
        subprocess.Popen(["xdg-open", str(Path(path).resolve())], start_new_session=True)


class Settings:
    def __init__(self, bundle):
        path = bundle.verify_file(CONFIG_LIBRARY)
        self.api = ctypes.CDLL(str(path), use_last_error=True, use_errno=True)
        self.api.nabbit_setting_get.argtypes = [ctypes.c_char_p, ctypes.c_void_p, ctypes.c_size_t]
        self.api.nabbit_setting_get.restype = ctypes.c_bool
        self.api.nabbit_setting_set.argtypes = [ctypes.c_char_p, ctypes.c_char_p]
        self.api.nabbit_setting_set.restype = ctypes.c_bool

    @staticmethod
    def error():
        if os.name == "nt":
            return ctypes.WinError(ctypes.get_last_error())
        code = ctypes.get_errno()
        return OSError(code, os.strerror(code))

    def get(self, key, default=""):
        value = ctypes.create_string_buffer(1024)
        if self.api.nabbit_setting_get(key.encode("ascii"), value, len(value)):
            return value.value.decode("utf-8")
        if (
            ctypes.get_last_error() == 1168
            if os.name == "nt"
            else ctypes.get_errno() == errno.ENODATA
        ):
            return default
        raise self.error()

    def set(self, key, value):
        if not self.api.nabbit_setting_set(key.encode("ascii"), value.encode("utf-8")):
            raise self.error()


def installed_release(workspace, verify=False, check=lambda: None):
    workspace = Path(workspace).resolve()
    result = read_json(workspace / "current-build.json")
    return release_record(workspace, result, verify, check)


def start_game(workspace):
    with installation_lock(workspace, tr("installation_busy")):
        recover_activation(workspace)
        release = installed_release(workspace, verify=True)
        environment = dict(os.environ, NABBIT_USER_DIR=str(user_directory()))
        return subprocess.Popen(
            [str(Path(release["directory"]) / GAME)],
            cwd=release["graphics"]["runtime"],
            env=environment,
            start_new_session=os.name != "nt",
            creationflags=subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0,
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
