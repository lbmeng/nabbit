"""Collect shaders and prepare real Vulkan pipelines before release activation."""

import os
from pathlib import Path
import re
import time

from collect_shaders import collect
from .archive import use_yaz0_library
from .preparation import file_digest, fingerprint, read_json
from .process import PreparationError


DEVICE_FIELDS = (
    "renderer",
    "vendor_id",
    "device_id",
    "driver_version",
    "api_version",
    "pipeline_cache_uuid",
)


def checked_report(path, programs):
    report = read_json(path, 65536)
    numbers = (
        "programs",
        "ready",
        "failed",
        "unsupported",
        "pipelines_created",
        "elapsed_ms",
        "spirv_cache_hits",
        "spirv_compiled",
        "pipeline_cache_loaded_bytes",
        "vendor_id",
        "device_id",
        "driver_version",
        "api_version",
    )
    if (
        not isinstance(report, dict)
        or type(report.get("schema")) is not int
        or report["schema"] != 1
        or any(type(report.get(name)) is not int or report[name] < 0 for name in numbers)
        or report.get("status") not in ("running", "complete", "failed")
        or type(report.get("cache_saved")) is not bool
        or not re.fullmatch(r"[0-9a-f]{64}", str(report.get("renderer", "")))
        or not re.fullmatch(r"[0-9a-f]{32}", str(report.get("pipeline_cache_uuid", "")))
        or report["programs"] != programs
        or report["ready"] + report["failed"] + report["unsupported"] > programs
    ):
        raise PreparationError("Invalid graphics preparation report")
    return report


def prepare_graphics(game, built, content, task):
    tool_root = Path(__file__).resolve().parent
    inputs = [tool_root.parent / "collect_shaders.py"]
    inputs += [
        tool_root / name
        for name in ("archive.py", "shader_resources.py", "shader_catalog.py", "nso.py")
    ]
    build = Path(built["directory"])
    decoder = build / "nabbit-yaz0.dll"
    identity = {
        "game": content,
        "collector": {str(path.name): file_digest(path) for path in inputs},
        "decoder": file_digest(decoder),
    }
    directory = task.root / "graphics"
    directory.mkdir(exist_ok=True)
    if directory.resolve() != directory:
        raise PreparationError("Graphics output directory cannot be a link")
    catalog = directory / (fingerprint(identity)[:24] + ".bin")

    def collect_action():
        use_yaz0_library(decoder)
        last = 0

        def progress(**event):
            nonlocal last
            now = time.monotonic()
            if now - last >= 0.25 or event.get("completed") == event.get("total"):
                task.emit("progress", **dict(event, operation="collect-shaders"))
                last = now

        result = collect(game, catalog, progress, task.check_cancelled)
        if type(result.get("programs")) is not int or result["programs"] <= 0:
            raise PreparationError("No supported shader programs were found in this game")
        return {
            "catalog": str(catalog),
            "sha256": file_digest(catalog, task.check_cancelled),
            "programs": result["programs"],
            "shaders": result["shaders"],
        }

    def valid_catalog(result):
        return (
            result.get("catalog") == str(catalog)
            and type(result.get("programs")) is int
            and result["programs"] > 0
            and file_digest(catalog, task.check_cancelled) == result["sha256"]
        )

    resource = task.stage("collect-shaders", identity, collect_action, valid_catalog)
    runtime = task.root / "runtime"
    runtime.mkdir(exist_ok=True)
    if runtime.resolve() != runtime:
        raise PreparationError("Runtime cache directory cannot be a link")
    report_path = directory / (task.run_id + ".json")
    log_user = task.root / "logs" / (task.run_id + "-graphics")
    environment = dict(os.environ, NABBIT_USER_DIR=str(log_user))

    def action():
        last = 0
        previous = None

        def progress():
            nonlocal last, previous
            now = time.monotonic()
            if now - last < 0.25:
                return
            last = now
            try:
                report = checked_report(report_path, resource["programs"])
            except (FileNotFoundError, PermissionError):
                return
            if report != previous:
                task.emit(
                    "progress",
                    operation="prepare-graphics",
                    completed=report["ready"],
                    total=report["programs"],
                    failed=report["failed"],
                    unsupported=report["unsupported"],
                    pipelines=report["pipelines_created"],
                    cache_hits=report["spirv_cache_hits"],
                    compiled=report["spirv_compiled"],
                    elapsed_ms=report["elapsed_ms"],
                )
                previous = report

        task.emit("log", stage="prepare-graphics", path=str(log_user / "logs/nabbit.log"))
        task.command(
            [build / "nabbit-game.exe", "--prepare-graphics", catalog, report_path],
            cwd=runtime,
            env=environment,
            timeout=1800,
            poll=progress,
        )
        report = checked_report(report_path, resource["programs"])
        if (
            report["status"] != "complete"
            or not report["cache_saved"]
            or report["ready"] != report["programs"]
            or report["failed"]
            or report["unsupported"]
            or not report["pipelines_created"]
        ):
            raise PreparationError(
                "Graphics preparation did not finish successfully; see the graphics log"
            )
        return {"report": str(report_path), "data": report}

    def valid_graphics(result):
        return (
            result.get("report") == str(report_path)
            and checked_report(report_path, resource["programs"]) == result["data"]
        )

    # Recheck the active device and cached payloads on every explicit preparation request
    graphics = task.stage(
        "prepare-graphics",
        {"exe": built["files"]["nabbit-game.exe"], "catalog": resource["sha256"]},
        action,
        valid_graphics,
        reuse=False,
    )["data"]
    return {
        "runtime": runtime.name,
        "catalog_sha256": resource["sha256"],
        "programs": resource["programs"],
        **{name: graphics[name] for name in DEVICE_FIELDS},
    }
