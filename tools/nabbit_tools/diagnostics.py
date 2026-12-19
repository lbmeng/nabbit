"""Export a bounded local support archive from an explicit allowlist."""

from datetime import datetime, timezone
import json
import os
from pathlib import Path
import platform
import re
import stat
import tempfile
import zipfile

from .host import GAME
from .i18n import tr
from .preparation import read_json, shared_reader


SETTINGS = {
    "input.keyboard_player",
    "input.deadzone",
    "input.rumble",
    "audio.volume",
    "audio.background_mute",
    "audio.channels",
    "window.pause_background",
    "window.show_fps",
    "graphics.vsync",
    "graphics.msaa",
    "graphics.fxaa",
    "graphics.anisotropy",
    "graphics.resolution",
    "window.fullscreen",
    "window.width",
    "window.height",
}
LANGUAGES = {
    "auto",
    "zh-Hans",
    "zh-Hant",
    "en-US",
    "en-GB",
    "ja",
    "fr",
    "fr-CA",
    "de",
    "it",
    "es",
    "es-419",
    "nl",
    "pt",
    "ru",
    "ko",
}
DEVICE_NUMBERS = {"vendor_id", "device_id", "driver_version", "api_version", "programs"}
LOG_LINE = re.compile(
    r"^\[(?:vk|shader|prepare|settings|save|audio|window|log)\]|"
    r"^\[audren\] (?:effect type|output |renderer |invalid |cannot )|"
    r"^(?:FATAL\b|ERROR\b|CMake Error|FAILED:)"
)
TASK_LOG = re.compile(r"[0-9a-f]{32}-(?:configure|compile|import|import-system)-[0-9]+\.log")
GPU_LOG = re.compile(r"(?:[0-9a-f]{32}-graphics|rollback-[0-9a-f]{32})")


def plain(path):
    path = Path(os.path.abspath(path))
    for part in (*reversed(path.parents), path):
        try:
            info = part.lstat()
        except FileNotFoundError:
            continue
        if stat.S_ISLNK(info.st_mode) or getattr(info, "st_file_attributes", 0) & 0x400:
            raise ValueError(tr("diagnostic_links"))
    return path


def tail(path, limit):
    path = plain(path)
    if not stat.S_ISREG(path.stat().st_mode):
        raise ValueError(tr("diagnostic_files"))
    with shared_reader(path) as stream:
        size = stream.seek(0, os.SEEK_END)
        stream.seek(max(0, size - limit))
        data = stream.read(limit)
    if size > limit:
        data = data.partition(b"\n")[2]
    return data.decode("utf-8", errors="replace")


def redact(text, roots):
    for root in sorted(set(str(root) for root in roots), key=len, reverse=True):
        if root:
            text = re.sub(re.escape(root), "<local-path>", text, flags=re.IGNORECASE)
            text = re.sub(
                re.escape(root.replace("\\", "/")), "<local-path>", text, flags=re.IGNORECASE
            )
    text = re.sub(
        r"(?i)\b[a-z]:[\\/][^\r\n]*|\\\\[^\r\n]+|/(?:home|Users|tmp|mnt|Volumes)/[^\r\n]*",
        "<local-path>",
        text,
    )
    text = re.sub(r"(?i)\b(?:[0-9a-f]{64}|[0-9a-f]{32})\b", "<redacted-hex>", text)
    text = re.sub(
        r"(?i)(?:prod|title)\.keys[^\r\n]*|\b\w*(?:key|token|password|secret)\w*\s*[:=][^\r\n]*",
        "<redacted-secret>",
        text,
    )
    return text


def settings_summary(path):
    text = tail(path, 65537)
    if path.stat().st_size > 65536:
        raise ValueError(tr("settings_size"))
    values = {}
    for line in text.splitlines():
        key, separator, value = line.partition("=")
        key, value = key.strip(), value.strip()
        if not separator:
            continue
        if key in SETTINGS and re.fullmatch(r"-?[0-9]{1,10}", value):
            values[key] = int(value)
        elif key == "game.language" and value in LANGUAGES:
            values[key] = value
    return values


def release_summary(workspace):
    data = read_json(plain(workspace / "current-build.json"))
    graphics = data.get("graphics", {}) if isinstance(data, dict) else {}
    if not isinstance(graphics, dict):
        graphics = {}
    result = {
        key: value
        for key, value in graphics.items()
        if key in DEVICE_NUMBERS and type(value) is int and 0 <= value <= 0xFFFFFFFF
    }
    for key in ("renderer", "catalog_sha256", "pipeline_cache_uuid"):
        value = graphics.get(key)
        if isinstance(value, str) and re.fullmatch(r"[0-9a-f]{32}|[0-9a-f]{64}", value):
            result[key] = value
    files = data.get("files", {}) if isinstance(data, dict) else {}
    executable = files.get(GAME, {}) if isinstance(files, dict) else {}
    digest = executable.get("sha256") if isinstance(executable, dict) else None
    if isinstance(digest, str) and re.fullmatch(r"[0-9a-f]{64}", digest):
        result["executable_sha256"] = digest
    return result


def task_summary(workspace):
    task = read_json(plain(workspace / "prepare.json"))
    if not isinstance(task, dict):
        return {}
    result = {}
    statuses = {"running", "complete", "failed", "cancelled"}
    if task.get("status") in statuses:
        result["status"] = task["status"]
    stages = task.get("stages", {})
    if isinstance(stages, dict):
        result["stages"] = {
            name: entry["status"]
            for name, entry in stages.items()
            if name
            in {
                "import",
                "import-system",
                "configure",
                "compile",
                "collect-shaders",
                "prepare-graphics",
                "publish",
            }
            and isinstance(entry, dict)
            and entry.get("status") in statuses
        }
    return result


def export_diagnostics(destination, user, workspace, version="unknown"):
    destination, user, workspace = plain(destination), plain(user), plain(workspace)
    if destination.suffix.lower() != ".zip":
        raise ValueError(tr("diagnostic_extension"))
    roots = (user, workspace, Path.home(), os.environ.get("LOCALAPPDATA", ""))
    omissions = []
    summary = {
        "schema": 1,
        "created_utc": datetime.now(timezone.utc).isoformat(),
        "platform": {
            "system": platform.system(),
            "release": platform.release(),
            "machine": platform.machine(),
        },
    }
    summary["launcher_version"] = (
        version if re.fullmatch(r"[A-Za-z0-9_.-]{1,64}", str(version)) else "unknown"
    )
    for name, function in (
        ("settings", lambda: settings_summary(user / "settings.ini")),
        ("release", lambda: release_summary(workspace)),
        ("preparation", lambda: task_summary(workspace)),
    ):
        try:
            summary[name] = function()
        except (OSError, ValueError, RuntimeError, TypeError):
            omissions.append(name + " unavailable")
    logs = []
    for age in range(5):
        logs.append(
            (f"logs/runtime-{age}.txt", user / "logs" / ("nabbit.log" + (f".{age}" if age else "")))
        )
    try:
        directory = plain(workspace / "logs")
        candidates = []
        with os.scandir(directory) as entries:
            for count, entry in enumerate(entries):
                if count >= 10000:
                    omissions.append("preparation log inventory truncated")
                    break
                if TASK_LOG.fullmatch(entry.name):
                    candidates.append(plain(entry.path))
                elif GPU_LOG.fullmatch(entry.name):
                    candidates.append(plain(Path(entry.path) / "logs/nabbit.log"))
        candidates = [path for path in candidates if path.is_file()]
        candidates.sort(key=lambda path: path.stat().st_mtime_ns, reverse=True)
        logs += [(f"logs/preparation-{i}.txt", path) for i, path in enumerate(candidates[:5])]
    except (OSError, ValueError):
        omissions.append("preparation logs unavailable")
    contents = {}
    for name, path in logs:
        try:
            lines = [
                redact(line, roots)[:1024]
                for line in tail(path, 256 * 1024).splitlines()
                if LOG_LINE.match(line)
            ]
            if lines:
                contents[name] = "\n".join(lines[-512:]) + "\n"
        except FileNotFoundError:
            continue
        except (OSError, ValueError):
            omissions.append(name + " unavailable")
    summary["omissions"] = omissions
    contents["summary.json"] = (
        json.dumps(summary, ensure_ascii=False, indent=2, sort_keys=True) + "\n"
    )
    contents["README.txt"] = tr("diagnostic_readme")
    destination.parent.mkdir(parents=True, exist_ok=True)
    temporary = None
    try:
        with tempfile.NamedTemporaryFile(
            prefix="nabbit-diagnostics-", suffix=".tmp", dir=destination.parent, delete=False
        ) as stream:
            temporary = Path(stream.name)
            with zipfile.ZipFile(stream, "w", compression=zipfile.ZIP_DEFLATED) as archive:
                for name, content in contents.items():
                    archive.writestr(name, content.encode("utf-8"))
            stream.flush()
            os.fsync(stream.fileno())
        os.replace(temporary, destination)
    finally:
        if temporary is not None:
            temporary.unlink(missing_ok=True)
    return destination
