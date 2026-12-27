"""Run unattended preparation against an isolated bundle with a synthetic worker."""

import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from link_fixtures import linked_entry
from nabbit_tools.bundle import APP_ICON, LAUNCHER, PATHS, PROGRAMS
from nabbit_tools.host import GAME, WINDOWS
from nabbit_tools.preparation import atomic_json, file_digest, read_json
from prepare_game import PRODUCT_FILES, product_inventory
from recomp_profile import arguments, profile


def setup_command(binary, fixture, directory, required):
    if shutil.disk_usage(directory).free >= required * 1024**3:
        return [binary]
    print(f"Using the test driver to provide {required} GiB for the preparation checks", flush=True)
    return [fixture, "--free-gib", str(required), binary]


def make_bundle(folder, launcher, fixture):
    files = {}
    names = PROGRAMS | {
        PATHS["worker"],
        PATHS["settings"],
        APP_ICON,
        "source/CMakeLists.txt",
        "runtime/graphics-sdk/graphics-sdk.json",
    }
    if not WINDOWS:
        names.add("runtime/toolchain/sysroot/usr/include/stdlib.h")
    for name in names:
        target = folder / name
        target.parent.mkdir(parents=True, exist_ok=True)
        if name in (LAUNCHER, PATHS["python"]):
            shutil.copy2(launcher if name == LAUNCHER else fixture, target)
        else:
            target.write_bytes(b"fixture")
        if name in PROGRAMS:
            target.chmod(0o755)
        files[name] = {"sha256": file_digest(target), "size": target.stat().st_size}
    atomic_json(folder / "bundle.json", dict(schema=1, version="test", paths=PATHS, files=files))
    return folder / LAUNCHER


def make_release(workspace, fixture):
    folder = workspace / "releases/test"
    (workspace / "runtime").mkdir(parents=True)
    for name in (*PRODUCT_FILES, "licenses/test.txt"):
        path = folder / name
        path.parent.mkdir(parents=True, exist_ok=True)
        if name == GAME:
            shutil.copy2(fixture, path)
        else:
            path.write_bytes(b"test")
    atomic_json(
        workspace / "next-build.json",
        dict(
            schema=1,
            graphics_prepared=True,
            graphics={"runtime": "runtime"},
            directory="releases/test",
            files=product_inventory(folder),
        ),
    )


def check_managed(root, binary, fixture, imported, env):
    document = profile()
    data = root / "Recomp Library" / "示例" / "recompdata"
    installation = data / "installation"
    other = root / "standalone-cache"
    variables = dict(env, RECOMPLAUNCHER="1", NABBIT_CACHE_DIR=str(other))

    def invoke(*args, expected=0):
        command = (
            setup_command(binary, fixture, root, 16) if args[0] == "--prepare-game" else [binary]
        )
        result = subprocess.run(
            [*command, *args],
            cwd=root,
            capture_output=True,
            timeout=45,
            env=dict(variables, RECOMPLAUNCHER_DATA=str(data)),
        )
        assert result.returncode == expected, (args, result.returncode, result.stderr)
        return result.stdout.decode("utf-8").strip()

    make_release(installation, fixture)
    user = data / "user"
    user.mkdir()
    settings = user / "settings.ini"
    original = b"schema=1\nlauncher.install=old-location\n"
    settings.write_bytes(original)
    assert Path(invoke("--cache-dir")) == data / "cache/launcher-v1"
    invoke("--play", root / "outside", expected=1)
    invoke("--prepare-game", "--install", root / "outside", "--game", imported, expected=1)
    assert not (root / "outside").exists()
    invoke(*arguments(document, "prepare", game=imported))
    assert not {"source", "update", "firmware", "keys"}.intersection(
        read_json(installation / "worker-input.json")
    )
    assert settings.read_bytes() == original
    for explicit in (True, False):
        workspace = data / "installation"
        args = ["--play", workspace] if explicit else arguments(document, "start")
        invoke(*args, expected=23)
        marker = read_json(workspace / "runtime/started.json")
        assert Path(marker["user"]).samefile(data / "user")
        assert Path(marker["exe"]).samefile(workspace / "releases/test" / GAME)
        assert (data / "user/settings.ini").read_bytes() == original
        if explicit:
            data = data.rename(root / "Moved with spaces")
    assert not other.exists() and not (data / "cache").exists()
    data = Path("relative")
    invoke("--cache-dir", expected=1)
    invoke("--play", expected=1)
    assert "--prepare-game" in invoke("--help")
    invoke("--verify-package")


def main():
    launcher, fixture = [Path(p).resolve() for p in sys.argv[1:]]
    with tempfile.TemporaryDirectory(prefix="nabbit-setup-") as tmp:
        root = Path(tmp).resolve()
        user = root / "user"
        user.mkdir()
        settings = user / "settings.ini"
        original = b"schema=1\nlauncher.install=standalone\n"
        settings.write_bytes(original)
        env = dict(
            os.environ, NABBIT_USER_DIR=str(user), NABBIT_OFFLINE="1", SDL_VIDEO_DRIVER="dummy"
        )
        binary = make_bundle(root / "bundle", launcher, fixture)
        workspace = root / "游戏 安装"
        game = root / "base=1.XCI"
        update = root / "update.nsp"
        keys = root / "prod.keys"
        firmware = root / "system.zip"
        imported = root / "existing import"
        imported.mkdir()
        for path in (game, update, keys, firmware, imported / "import.json"):
            path.write_bytes(b"synthetic")
        # An empty directory adds no undeclared files to the package
        empty = root / "empty"
        empty.mkdir()
        subprocess.run([binary, "--verify-package"], env=env, cwd=root, timeout=45, check=True)
        with linked_entry(binary.parent / "foreign", empty):
            blocked = subprocess.run(
                [binary, "--verify-package"], env=env, cwd=root, timeout=45, capture_output=True
            )
            assert blocked.returncode == 1, blocked.stderr
        check_managed(root, binary, fixture, imported, env)

        command = [binary]

        def run(*args, code=0, install=workspace):
            destination = [] if install is None else ["--install", install]
            result = subprocess.run(
                [*command, "--prepare-game", *destination, *args],
                env=env,
                cwd=root,
                timeout=45,
                capture_output=True,
            )
            assert result.returncode == code, (result.returncode, result.stderr)
            assert settings.read_bytes() == original and not list(workspace.glob("request-*.json"))
            assert str(keys).encode() not in result.stdout
            lines = result.stdout.decode("utf-8").splitlines()
            assert all(line.startswith("progress ") for line in lines), lines
            progress = [float(line.split()[1]) for line in lines]
            assert all(0 <= p <= 1 for p in progress) and progress == sorted(progress)
            if code:
                assert 1 not in progress
            else:
                assert len(progress) >= 5 and progress[-1] == 1
            return result.stderr

        assert b"wrong-input game " in run("--game", root / "unavailable.nup", code=2)
        assert b"wrong-input keys " in run("--game", game, code=2)
        assert b"wrong-input keys " in run("--game", imported, "--firmware", firmware, code=2)
        assert b"wrong-input firmware " in run("--game", imported, "--firmware", update, code=2)
        assert b"wrong-input update " in run("--game", imported, "--update", update, code=2)
        run("--game", imported, "--game", game, code=2)
        run("--unknown", game, code=2)
        run("--game", code=2)
        run("--game=", code=2)
        run("--game", imported, install=None, code=2)
        run("--game", imported, install="relative", code=2)
        assert not workspace.exists()
        make_release(workspace, fixture)
        command = [fixture, "--free-gib", "15", binary]
        assert b"16 GiB" in run("--game", imported, code=1)
        command = [fixture, "--free-gib", "23", binary]
        assert b"24 GiB" in run("--game", game, "--keys", keys, code=1)
        assert not (workspace / "current-build.json").exists()
        assert not (workspace / "worker-input.json").exists()
        command = setup_command(binary, fixture, workspace, 24)
        run(f"--game={game}", f"--keys={keys}", f"--firmware={firmware}", f"--update={update}")
        record = read_json(workspace / "worker-input.json")
        for name, path in (
            ("source", game),
            ("keys", keys),
            ("update", update),
            ("firmware", firmware),
        ):
            assert Path(record[name]).samefile(path)
        run("--game", imported)
        record = read_json(workspace / "worker-input.json")
        assert Path(record["game"]).samefile(imported)
        assert not {"source", "update", "keys", "firmware", "nstool"}.intersection(record)
        current = workspace / "current-build.json"
        before = current.read_bytes()
        (workspace / "worker-fail").touch()
        run("--game", imported, code=1)
        assert current.read_bytes() == before
        (workspace / "worker-fail").unlink()
        (workspace / "worker-cancel").touch()
        run("--game", imported, code=130)
        (workspace / "worker-cancel").unlink()
        hold = workspace / "worker-hold"
        for graceful in [False] if WINDOWS else [False, True]:
            hold.touch()
            with subprocess.Popen(
                [*command, "--prepare-game", "--install", workspace, "--game", imported],
                env=env,
                cwd=root,
                stdout=subprocess.PIPE,
            ) as worker:
                assert any(line.startswith(b"progress 0.97 ") for line in worker.stdout)
                assert not list(workspace.glob("request-*.json"))
                if graceful:
                    worker.terminate()
                    assert worker.wait(timeout=10) == 130
                    assert read_json(workspace / "cancel.json")["run_id"] == "a" * 32
                else:
                    worker.kill()
                    assert worker.wait(timeout=10) != 0
            assert current.read_bytes() == before
            hold.unlink()
            run("--game", imported)
        assert current.read_bytes() == before and not list(workspace.glob("request-*.json"))
        (workspace / "releases/test/generated/main.bin").write_bytes(b"damaged")
        run("--game", imported, code=1)
    print("Headless game preparation, optional arguments, progress and failure handling passed")


if __name__ == "__main__":
    main()
