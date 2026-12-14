"""Bounded save archives and atomic generation changes under the game lock."""

from contextlib import contextmanager
import ctypes
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import re
import shutil
import stat
import tempfile
import time
import uuid
import zipfile

from .content_meta import NABBIT_TITLE_ID
from .i18n import tr


TITLE = f"{NABBIT_TITLE_ID:016x}"
LIMIT = 512 * 1024 * 1024
ENTRY_LIMIT = 4096
GENERATION = re.compile(r"gen-[0-9a-f]{16}")


def _plain(path):
    path = Path(os.path.abspath(path))
    for part in (*reversed(path.parents), path):
        try:
            info = part.lstat()
        except FileNotFoundError:
            continue
        if stat.S_ISLNK(info.st_mode) or getattr(info, "st_file_attributes", 0) & 0x400:
            raise ValueError(tr("save_links"))
    return path


def _name(name):
    if not isinstance(name, str) or not name or len(name.encode("utf-8")) > 768:
        raise ValueError(tr("invalid_save_name"))
    parts = name.split("/")
    if len(parts) > 16:
        raise ValueError(tr("save_depth"))
    for part in parts:
        device = part.split(".")[0].upper()
        if (
            not part
            or part in {".", ".."}
            or part[-1:] in {".", " "}
            or any(ord(c) < 32 or c in '\\:*?"<>|' for c in part)
            or device in {"CON", "PRN", "AUX", "NUL"}
            or re.fullmatch(r"(?:COM|LPT)[1-9]", device)
        ):
            raise ValueError(tr("unsafe_save_name"))
    return name


def _namespace(files, directories):
    if (
        not isinstance(files, dict)
        or not isinstance(directories, list)
        or len(files) + len(directories) > ENTRY_LIMIT
    ):
        raise ValueError(tr("invalid_save_inventory"))
    names = set()
    for name in [*files, *directories]:
        folded = _name(name).casefold()
        if folded in names:
            raise ValueError(tr("duplicate_save"))
        names.add(folded)
    dirs = {name.casefold() for name in directories}
    for name in [*files, *directories]:
        for parent in PurePosixPath(name).parents:
            if str(parent) != "." and str(parent).casefold() not in dirs:
                raise ValueError(tr("missing_save_parent"))
    total = 0
    for record in files.values():
        if (
            not isinstance(record, dict)
            or type(record.get("size")) is not int
            or not 0 <= record["size"] <= LIMIT
            or not isinstance(record.get("sha256"), str)
            or not re.fullmatch("[0-9a-f]{64}", record["sha256"])
        ):
            raise ValueError(tr("invalid_save_record"))
        total += record["size"]
    if total > LIMIT:
        raise ValueError(tr("save_limit"))


def _digest(path):
    before = path.stat()
    digest = hashlib.sha256()
    consumed = 0
    with path.open("rb") as stream:
        while data := stream.read(1024 * 1024):
            consumed += len(data)
            if consumed > LIMIT:
                raise ValueError(tr("save_grew"))
            digest.update(data)
    after = path.stat()
    if consumed != before.st_size or (before.st_size, before.st_mtime_ns, before.st_ino) != (
        after.st_size,
        after.st_mtime_ns,
        after.st_ino,
    ):
        raise ValueError(tr("save_read_changed"))
    return {"size": before.st_size, "sha256": digest.hexdigest()}


def _copy_payload(incoming, outgoing, record):
    digest, copied = hashlib.sha256(), 0
    while data := incoming.read(min(1024 * 1024, record["size"] - copied + 1)):
        copied += len(data)
        if copied > record["size"]:
            raise ValueError(tr("save_declared_size"))
        digest.update(data)
        outgoing.write(data)
    if copied != record["size"] or digest.hexdigest() != record["sha256"]:
        raise ValueError(tr("save_checksum"))


def _inventory(root):
    files, directories, total = {}, [], 0
    for parent, dirs, names in os.walk(root, followlinks=False):
        for name in [*dirs, *names]:
            path = _plain(Path(parent) / name)
            relative = path.relative_to(root).as_posix()
            _name(relative)
            if path.is_dir():
                directories.append(relative)
            elif path.is_file():
                total += path.stat().st_size
                if total > LIMIT:
                    raise ValueError(tr("save_limit"))
                files[relative] = _digest(path)
            else:
                raise ValueError(tr("save_not_regular"))
            if len(files) + len(directories) > ENTRY_LIMIT:
                raise ValueError(tr("save_entries"))
    _namespace(files, directories)
    return {"files": files, "directories": sorted(directories)}


def _move(source, destination, replace=False):
    _plain(source)
    _plain(destination)
    if os.name == "nt":
        from ctypes import wintypes as w

        api = ctypes.WinDLL("kernel32", use_last_error=True)
        api.MoveFileExW.argtypes, api.MoveFileExW.restype = [w.LPCWSTR, w.LPCWSTR, w.DWORD], w.BOOL
        if not api.MoveFileExW(str(source), str(destination), 8 | int(replace)):
            raise ctypes.WinError(ctypes.get_last_error())
    else:
        if not replace and destination.exists():
            raise FileExistsError(destination)
        os.replace(source, destination)
        descriptor = os.open(destination.parent, os.O_RDONLY)
        try:
            os.fsync(descriptor)
        finally:
            os.close(descriptor)


@contextmanager
def _lock(root):
    _plain(root).mkdir(parents=True, exist_ok=True)
    path = _plain(root / "lock")
    if os.name == "nt":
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
        api.CloseHandle.argtypes, api.CloseHandle.restype = [w.HANDLE], w.BOOL
        handle = api.CreateFileW(str(path), 0xC0000000, 0, None, 4, 0x80, None)
        if handle == ctypes.c_void_p(-1).value:
            error = ctypes.get_last_error()
            if error == 32:
                raise RuntimeError(tr("save_busy"))
            raise ctypes.WinError(error)
        try:
            yield
        finally:
            api.CloseHandle(handle)
    else:
        import fcntl

        with path.open("a+b") as stream:
            try:
                fcntl.flock(stream, fcntl.LOCK_EX | fcntl.LOCK_NB)
            except BlockingIOError as error:
                raise RuntimeError(tr("save_busy")) from error
            yield


class Saves:
    def __init__(self, user, profile):
        if (
            not isinstance(profile, str)
            or not re.fullmatch("[0-9a-f]{32}", profile)
            or profile == "0" * 32
        ):
            raise ValueError(tr("invalid_profile"))
        self.user, self.profile = _plain(user), profile
        self.root = _plain(self.user / "save" / TITLE / profile)
        self.backups = _plain(self.user / "backups" / TITLE / profile)

    def _current(self, optional=False):
        pointer = _plain(self.root / "current")
        try:
            with pointer.open("rb") as stream:
                data = stream.read(21)
        except FileNotFoundError:
            if optional:
                return None
            raise ValueError(tr("no_save")) from None
        if not re.fullmatch(b"gen-[0-9a-f]{16}", data):
            raise ValueError(tr("invalid_pointer"))
        path = _plain(self.root / data.decode("ascii"))
        if not path.is_dir():
            raise ValueError(tr("missing_generation"))
        return path

    def _export(self, destination):
        source = self._current()
        destination = _plain(destination)
        if destination.is_relative_to(self.user / "save"):
            raise ValueError(tr("export_outside"))
        snapshot = _inventory(source)
        manifest = dict(
            schema=1, title=TITLE, profile=self.profile, generation=source.name, **snapshot
        )
        destination.parent.mkdir(parents=True, exist_ok=True)
        temporary = destination.with_name(destination.name + "." + uuid.uuid4().hex + ".tmp")
        try:
            with zipfile.ZipFile(temporary, "x", zipfile.ZIP_DEFLATED) as archive:
                archive.writestr(
                    "manifest.json", json.dumps(manifest, ensure_ascii=False, sort_keys=True) + "\n"
                )
                for name in snapshot["directories"]:
                    archive.writestr("files/" + name + "/", b"")
                for name in sorted(snapshot["files"]):
                    with (
                        (source / name).open("rb") as incoming,
                        archive.open("files/" + name, "w") as outgoing,
                    ):
                        _copy_payload(incoming, outgoing, snapshot["files"][name])
            if _inventory(source) != snapshot:
                raise ValueError(tr("save_export_changed"))
            with temporary.open("r+b") as stream:
                os.fsync(stream.fileno())
            _move(temporary, destination, replace=True)
        finally:
            temporary.unlink(missing_ok=True)
        return destination

    def export(self, destination):
        with _lock(self.root):
            return self._export(destination)

    def _backup(self):
        _plain(self.backups).mkdir(parents=True, exist_ok=True)
        name = time.strftime("save-%Y%m%d-%H%M%S-") + uuid.uuid4().hex[:12] + ".zip"
        return self._export(self.backups / name)

    def backup(self):
        with _lock(self.root):
            return self._backup()

    def _read_archive(self, source, stage):
        if source.stat().st_size > LIMIT + 16 * 1024 * 1024:
            raise ValueError(tr("archive_size"))
        with zipfile.ZipFile(source) as archive:
            entries = archive.infolist()
            if len(entries) > ENTRY_LIMIT + 1 or len({entry.filename for entry in entries}) != len(
                entries
            ):
                raise ValueError(tr("archive_entries"))
            info = archive.getinfo("manifest.json")
            if info.file_size > 1024 * 1024:
                raise ValueError(tr("manifest_size"))
            manifest = json.loads(archive.read(info))
            if (
                not isinstance(manifest, dict)
                or type(manifest.get("schema")) is not int
                or manifest["schema"] != 1
                or manifest.get("title") != TITLE
            ):
                raise ValueError(tr("archive_format"))
            files, directories = manifest.get("files"), manifest.get("directories")
            _namespace(files, directories)
            wanted = {
                "manifest.json",
                *("files/" + name for name in files),
                *("files/" + name + "/" for name in directories),
            }
            if {entry.filename for entry in entries} != wanted:
                raise ValueError(tr("archive_inventory"))
            for entry in entries:
                mode = (entry.external_attr >> 16) & 0o170000
                if (
                    entry.flag_bits & 1
                    or mode not in {0, stat.S_IFDIR if entry.is_dir() else stat.S_IFREG}
                    or (entry.is_dir() and entry.file_size)
                ):
                    raise ValueError(tr("archive_link"))
            for name in sorted(directories, key=lambda value: len(value.split("/"))):
                (stage / name).mkdir()
            for name, record in files.items():
                entry = archive.getinfo("files/" + name)
                if entry.is_dir() or entry.file_size != record["size"]:
                    raise ValueError(tr("archive_file_size"))
                with archive.open(entry) as incoming, (stage / name).open("xb") as outgoing:
                    _copy_payload(incoming, outgoing, record)
                    outgoing.flush()
                    os.fsync(outgoing.fileno())
            return {"files": files, "directories": sorted(directories)}

    def restore(self, source):
        source = _plain(source)
        with _lock(self.root):
            previous = self._current(optional=True)
            if source.is_relative_to(self.user / "save") or self.root.is_relative_to(source):
                raise ValueError(tr("import_outside"))
            stage = Path(tempfile.mkdtemp(prefix="pending-import-", dir=self.root))
            pointer = self.root / ("current-import-" + uuid.uuid4().hex + ".tmp")
            try:
                if source.is_dir():
                    snapshot = _inventory(source)
                    for name in snapshot["directories"]:
                        (stage / name).mkdir(parents=True, exist_ok=True)
                    for name in snapshot["files"]:
                        with (
                            (source / name).open("rb") as incoming,
                            (stage / name).open("xb") as outgoing,
                        ):
                            _copy_payload(incoming, outgoing, snapshot["files"][name])
                            outgoing.flush()
                            os.fsync(outgoing.fileno())
                    if _inventory(stage) != snapshot:
                        raise ValueError(tr("save_copy_changed"))
                else:
                    snapshot = self._read_archive(source, stage)
                if not snapshot["files"]:
                    raise ValueError(tr("empty_save"))
                backup = self._backup() if previous else None
                generations = [
                    int(path.name[4:], 16)
                    for path in self.root.iterdir()
                    if GENERATION.fullmatch(path.name)
                ]
                number = max(generations, default=0) + 1
                if number >= 1 << 64:
                    raise ValueError(tr("generation_limit"))
                destination = self.root / f"gen-{number:016x}"
                _move(stage, destination)
                with pointer.open("xb") as stream:
                    stream.write(destination.name.encode("ascii"))
                    stream.flush()
                    os.fsync(stream.fileno())
                _move(pointer, self.root / "current", replace=True)
                return {"generation": destination.name, "backup": str(backup) if backup else None}
            finally:
                pointer.unlink(missing_ok=True)
                if stage.exists():
                    _plain(stage)
                    if stage.parent != self.root:
                        raise ValueError(tr("invalid_cleanup"))
                    shutil.rmtree(stage)

    def prune(self, keep=5):
        if type(keep) is not int or not 2 <= keep <= 100:
            raise ValueError(tr("min_generations"))
        with _lock(self.root):
            current = self._current()
            generations = sorted(
                (path for path in self.root.iterdir() if GENERATION.fullmatch(path.name)),
                reverse=True,
            )
            retained = {current, *[path for path in generations if path != current][: keep - 1]}
            removed = [path for path in generations if path not in retained]
            for path in removed:
                _plain(path)
                if path.parent != self.root or not path.is_dir():
                    raise ValueError(tr("invalid_generation"))
                _inventory(path)
            for path in removed:
                shutil.rmtree(path)
            return [path.name for path in removed]
