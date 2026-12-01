"""Subprocess adapter for the documented NSTool 1.9.2 extraction contract."""

import json
import math
from pathlib import Path
import re
import subprocess
import threading

from .package import ImportFailure


class Nstool:
    VERSION = "1.9.2"

    def __init__(self, command: list[str], keys: Path, work: Path, timeout: float = 600):
        if not command or not math.isfinite(timeout) or timeout <= 0:
            raise ImportFailure("invalid NSTool command or timeout")
        self.command = command
        self.keys = Path(keys).resolve(strict=True)
        if not self.keys.is_file():
            raise ImportFailure("keyset must be a regular file")
        self.work = Path(work).resolve(strict=True)
        self.timeout = timeout
        self.log = self.work / "backend.jsonl"
        self.version = None

    def _run(self, arguments: list[str], operation: str) -> tuple[int, bytes, bool]:
        tail = bytearray()
        unreadable = False
        process = subprocess.Popen(
            self.command + arguments,
            cwd=self.work,
            stdin=subprocess.DEVNULL,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            shell=False,
        )

        def drain():
            nonlocal unreadable
            while block := process.stdout.read(4096):
                tail.extend(block)
                if re.search(
                    rb"\[WARNING\][^\r\n]*(?:not readable|Failed to extract|was invalid.*skipped)",
                    tail,
                ):
                    unreadable = True
                del tail[:-65536]

        reader = threading.Thread(target=drain, daemon=True)
        reader.start()
        timed_out = False
        try:
            try:
                code = process.wait(timeout=self.timeout)
            except subprocess.TimeoutExpired:
                timed_out = True
                process.kill()
                code = process.wait()
        except BaseException:
            process.kill()
            process.wait()
            raise
        finally:
            reader.join()
            process.stdout.close()
        # Do not forward or persist tool output, which may contain key material
        with self.log.open("a", encoding="utf-8", newline="\n") as output:
            output.write(
                json.dumps(
                    {
                        "operation": operation,
                        "exit_code": code,
                        "timeout": timed_out,
                        "unreadable_partition": unreadable,
                    }
                )
                + "\n"
            )
        if timed_out:
            raise ImportFailure(f"NSTool timed out during {operation}; scratch data was retained")
        return code, bytes(tail), unreadable

    def check_version(self) -> str:
        code, output, _ = self._run(["--help"], "version")
        match = re.search(rb"\bNSTool v([0-9]+\.[0-9]+\.[0-9]+)\b", output)
        if code not in (0, 1) or not match or match[1].decode() != self.VERSION:
            raise ImportFailure(f"this adapter requires NSTool {self.VERSION}")
        self.version = self.VERSION
        return self.version

    def extract(
        self,
        source: Path,
        destination: Path,
        *,
        tickets: tuple[Path, ...] = (),
        base: Path | None = None,
    ) -> None:
        if self.version is None:
            self.check_version()
        destination.mkdir(mode=0o700)
        arguments = ["-k", str(self.keys), "-t", "nca"]
        for ticket in tickets:
            arguments.extend(("--tik", str(ticket)))
        if base is not None:
            arguments.extend(("--basenca", str(base)))
        arguments.extend(("-x", str(destination), str(source)))
        code, _, unreadable = self._run(arguments, "extract")
        if code or unreadable:
            detail = f"exit code {code}" if code else "unreadable or skipped NCA partition"
            raise ImportFailure(
                f"NSTool extraction failed ({detail}); check keys, tickets and NCA support"
            )
