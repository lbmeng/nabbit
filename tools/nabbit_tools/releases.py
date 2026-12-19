"""Verified installation releases with recoverable activation and rollback."""

import ctypes
import os
from pathlib import Path
import re
import uuid

from .host import GAME
from .i18n import tr
from .preparation import atomic_json, file_digest, installation_lock, read_json
from .process import Cancelled, PreparationError, run_command


def release_record(workspace, result, verify=False, check=lambda: None):
    from prepare_game import product_inventory

    workspace = Path(workspace).resolve()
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
    if not (directory / GAME).is_file() or (
        os.name != "nt" and not os.access(directory / GAME, os.X_OK)
    ):
        raise PreparationError(tr("unusable_program"))
    return result


def optional_record(path):
    try:
        return read_json(path)
    except FileNotFoundError:
        return None


def same_version(left, right):
    return (
        isinstance(left, dict)
        and isinstance(right, dict)
        and isinstance(left.get("directory"), str)
        and isinstance(right.get("directory"), str)
        and left.get("files") == right.get("files")
        and Path(left["directory"]).name == Path(right["directory"]).name
    )


def recover_activation(workspace):
    """Recover pointer metadata while the caller holds the installation lock."""
    workspace = Path(workspace)
    journal_path = workspace / "release-transition.json"
    journal = optional_record(journal_path)
    if journal is None:
        return
    if (
        not isinstance(journal, dict)
        or journal.get("schema") != 1
        or set(journal) != {"schema", "before", "after", "previous"}
        or not isinstance(journal["after"], dict)
        or any(
            journal[key] is not None and not isinstance(journal[key], dict)
            for key in ("before", "previous")
        )
    ):
        raise PreparationError(tr("invalid_transition"))
    current = optional_record(workspace / "current-build.json")
    if current == journal["after"]:
        before = journal["before"]
        previous = before if before and not same_version(before, current) else journal["previous"]
    elif current == journal["before"]:
        previous = journal["previous"]
    else:
        raise PreparationError(tr("changed_transition"))
    if previous is None:
        (workspace / "previous-build.json").unlink(missing_ok=True)
    else:
        atomic_json(workspace / "previous-build.json", previous)
    journal_path.unlink()


def activate_release(workspace, result):
    """Publish one atomic current pointer; callers already own the task lock."""
    workspace = Path(workspace)
    recover_activation(workspace)
    current = optional_record(workspace / "current-build.json")
    if current == result:
        return
    journal = {
        "schema": 1,
        "before": current,
        "after": result,
        "previous": optional_record(workspace / "previous-build.json"),
    }
    atomic_json(workspace / "release-transition.json", journal)
    if current is not None and not same_version(current, result):
        atomic_json(workspace / "previous-build.json", current)
    atomic_json(workspace / "current-build.json", result)
    # A cleanup failure must not turn a completed activation into a failed update
    try:
        (workspace / "release-transition.json").unlink()
    except OSError:
        pass


def running_programs(directory):
    directory = Path(directory).resolve()
    found = []
    if os.name != "nt":
        for entry in Path("/proc").glob("[0-9]*"):
            try:
                if (entry / "exe").resolve(strict=True).is_relative_to(directory):
                    found.append(int(entry.name))
            except OSError:
                pass
        return found
    from ctypes import wintypes as w

    api = ctypes.WinDLL("kernel32", use_last_error=True)
    api.K32EnumProcesses.argtypes = [ctypes.POINTER(w.DWORD), w.DWORD, ctypes.POINTER(w.DWORD)]
    api.K32EnumProcesses.restype = w.BOOL
    api.OpenProcess.argtypes = [w.DWORD, w.BOOL, w.DWORD]
    api.OpenProcess.restype = w.HANDLE
    api.QueryFullProcessImageNameW.argtypes = [w.HANDLE, w.DWORD, w.LPWSTR, ctypes.POINTER(w.DWORD)]
    api.QueryFullProcessImageNameW.restype = w.BOOL
    api.CloseHandle.argtypes = [w.HANDLE]
    api.CloseHandle.restype = w.BOOL
    capacity = 1024
    while True:
        ids, used = (w.DWORD * capacity)(), w.DWORD()
        if not api.K32EnumProcesses(ids, ctypes.sizeof(ids), ctypes.byref(used)):
            raise ctypes.WinError(ctypes.get_last_error())
        if used.value < ctypes.sizeof(ids):
            break
        capacity *= 2
        if capacity > 65536:
            raise PreparationError(tr("too_many_processes"))
    for pid in ids[: used.value // ctypes.sizeof(w.DWORD)]:
        handle = api.OpenProcess(0x1000, False, pid)
        if not handle:
            continue
        try:
            length = w.DWORD(32768)
            path = ctypes.create_unicode_buffer(length.value)
            if api.QueryFullProcessImageNameW(handle, 0, path, ctypes.byref(length)) and Path(
                path.value
            ).resolve().is_relative_to(directory):
                found.append(pid)
        finally:
            api.CloseHandle(handle)
    return found


def prewarm_release(workspace, release, notify=lambda event: None, cancelled=lambda: False):
    from .graphics_preparation import checked_report, DEVICE_FIELDS

    workspace = Path(workspace)

    def check():
        if cancelled():
            raise Cancelled(tr("rollback_cancelled"))

    check()
    graphics = release["graphics"]
    programs, digest = graphics.get("programs"), graphics.get("catalog_sha256")
    if (
        type(programs) is not int
        or not 0 < programs <= 100000
        or not isinstance(digest, str)
        or not re.fullmatch(r"[0-9a-f]{64}", digest)
    ):
        raise PreparationError(tr("invalid_graphics"))
    directory = workspace / "graphics"
    if directory.resolve() != directory:
        raise PreparationError(tr("graphics_link"))
    candidates = list(directory.glob("*.bin"))
    if len(candidates) > 1024:
        raise PreparationError(tr("too_many_catalogs"))
    catalog = next(
        (
            path
            for path in candidates
            if path.resolve() == path
            and path.is_file()
            and path.stat().st_size <= 512 * 1024 * 1024
            and file_digest(path, check) == digest
        ),
        None,
    )
    if catalog is None:
        raise PreparationError(tr("missing_catalog"))
    identifier = "rollback-" + uuid.uuid4().hex
    report_path = directory / (identifier + ".json")
    log_user = workspace / "logs" / identifier
    environment = dict(os.environ, NABBIT_USER_DIR=str(log_user))
    notify({"type": "log", "path": str(log_user / "logs/nabbit.log")})
    # Older releases cannot retry report replacement while a Windows reader holds it
    notify({"type": "stage", "stage": "rollback-graphics", "status": "running"})
    run_command(
        [Path(release["directory"]) / GAME, "--prepare-graphics", catalog, report_path],
        cwd=graphics["runtime"],
        env=environment,
        timeout=1800,
        cancelled=cancelled,
        output=lambda text: notify({"type": "output", "text": text}),
    )
    report = checked_report(report_path, programs)
    if (
        report["status"] != "complete"
        or not report["cache_saved"]
        or report["ready"] != programs
        or report["failed"]
        or report["unsupported"]
        or not report["pipelines_created"]
    ):
        raise PreparationError(tr("rollback_graphics_failed"))
    notify({"type": "stage", "stage": "rollback-graphics", "status": "complete"})
    return dict(release, graphics={**graphics, **{field: report[field] for field in DEVICE_FIELDS}})


def rollback_release(workspace, notify=lambda event: None, cancelled=lambda: False):
    workspace = Path(workspace).resolve()

    def check():
        if cancelled():
            raise Cancelled(tr("rollback_cancelled"))

    with installation_lock(workspace, tr("installation_busy")):
        recover_activation(workspace)
        check()
        if running_programs(workspace / "releases"):
            raise PreparationError(tr("close_before_rollback"))
        current = optional_record(workspace / "current-build.json")
        previous = release_record(
            workspace, optional_record(workspace / "previous-build.json"), verify=True, check=check
        )
        if same_version(previous, current):
            raise PreparationError(tr("no_previous"))
        prepared = prewarm_release(workspace, previous, notify, cancelled)
        check()
        activate_release(workspace, prepared)
        return prepared
