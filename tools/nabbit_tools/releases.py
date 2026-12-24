"""Publish release pointers from the preparation worker under its task lock."""

from pathlib import Path

from .preparation import atomic_json, read_json
from .process import PreparationError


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
        raise PreparationError("The interrupted release transition is invalid")
    current = optional_record(workspace / "current-build.json")
    if current == journal["after"]:
        before = journal["before"]
        previous = before if before and not same_version(before, current) else journal["previous"]
    elif current == journal["before"]:
        previous = journal["previous"]
    else:
        raise PreparationError("The release changed outside its interrupted transition")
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
