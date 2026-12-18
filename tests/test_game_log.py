import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time


def run(executable, directory, marker, *, local=False, expected=0):
    env = dict(os.environ)
    env.pop("NABBIT_USER_DIR", None)
    env[
        ("LOCALAPPDATA" if os.name == "nt" else "XDG_DATA_HOME") if local else "NABBIT_USER_DIR"
    ] = str(directory)
    result = subprocess.run([executable, marker], env=env, capture_output=True, timeout=10)
    assert result.returncode == expected, (result.returncode, result.stderr)
    return result


def main():
    executable = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(prefix="nabbit-log-", dir=executable.parent) as temporary:
        root = Path(temporary)
        user = root / "用户日志" / "nested" / "user"
        logs = user / "logs"
        # Eight separate processes must retain exactly the latest five runs
        for number in range(8):
            marker = f"run-{number}"
            result = run(executable, user, marker)
            assert result.stdout == result.stderr == b""
            assert len(list(logs.glob("nabbit.log*"))) == min(number + 1, 5)
            for age in range(min(number + 1, 5)):
                path = logs / ("nabbit.log" + (f".{age}" if age else ""))
                content = path.read_text(encoding="utf-8")
                expected = f"run-{number - age}"
                assert content.count("[log] Nabbit started ") == 1
                assert f"stderr:{expected}\n" in content
                assert f"stdout:{expected}\n" in content
                assert "native stderr\n" in content
        sentinel = logs / "unrelated.txt"
        sentinel.write_text("keep me\n", encoding="utf-8")

        # A GUI launch without inherited standard handles must also log output
        env = dict(os.environ, NABBIT_USER_DIR=str(user))
        subprocess.run(
            [executable, "detached"],
            env=env,
            close_fds=True,
            creationflags=getattr(subprocess, "DETACHED_PROCESS", 0),
            stdout=subprocess.DEVNULL if os.name != "nt" else None,
            check=True,
            timeout=10,
        )
        content = (logs / "nabbit.log").read_text(encoding="utf-8")
        if os.name == "nt":
            assert "initial descriptors: -2 -2; console: 0" in content, content
        else:
            assert "initial descriptors: 1 2; console: 0" in content, content
        assert "stderr:detached\n" in content and "stdout:detached\n" in content

        # An active writer owns the directory; another process must not rotate it
        writer = subprocess.Popen(
            [executable, "active", "hold"],
            env=env,
            cwd=root,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )
        try:
            # Opening the previous log during rotation can block its rename on Windows
            ready = root / "writer.ready"
            deadline = time.monotonic() + 5
            while not ready.is_file():
                assert writer.poll() is None
                if time.monotonic() >= deadline:
                    raise AssertionError("writer did not become ready")
                time.sleep(0.02)
            content = (logs / "nabbit.log").read_text(encoding="utf-8")
            assert "stderr:active\n" in content and "ready\n" in content
            before = {p.name: p.read_bytes() for p in logs.glob("nabbit.log*")}
            result = run(executable, user, "contender", expected=2)
            assert b"lock the log directory" in result.stderr
            assert before == {p.name: p.read_bytes() for p in logs.glob("nabbit.log*")}
        finally:
            writer.kill()
            writer.wait(timeout=5)
        # Abrupt termination must leave the unbuffered diagnostic and release the lock
        run(executable, user, "after-crash")
        assert "stderr:active\n" in (logs / "nabbit.log.1").read_text(encoding="utf-8")
        assert sentinel.read_text(encoding="utf-8") == "keep me\n"

        # A blocked archive must not be silently ignored or truncate the current log
        current = (logs / "nabbit.log").read_bytes()
        oldest = logs / "nabbit.log.4"
        oldest.unlink()
        oldest.mkdir()
        result = run(executable, user, "blocked", expected=2)
        assert b"rotate the previous run logs" in result.stderr
        assert (logs / "nabbit.log").read_bytes() == current

        local = root / "local"
        run(executable, local, "default-location", local=True)
        assert "stdout:default-location\n" in (local / "Nabbit/logs/nabbit.log").read_text(
            encoding="utf-8"
        )
        blocked = root / "not-a-directory"
        blocked.write_text("keep me\n", encoding="utf-8")
        run(executable, blocked, "bad-directory", expected=2)
        assert blocked.read_text(encoding="utf-8") == "keep me\n"
    print("Per-run retention, GUI streams, Unicode paths, lock and failure checks passed")


if __name__ == "__main__":
    main()
