"""Import selected application content into a complete, versioned game folder."""

from contextlib import ExitStack
from dataclasses import dataclass
import json
import os
from pathlib import Path
import re
import shutil
import stat
import tempfile

from .content_meta import APPLICATION, PATCH, PROGRAM, CONTROL, NABBIT_TITLE_ID
from .content_meta import Content, parse_cnmt, select_base, select_patch
from .nso import FormatError, inspect_npdm, parse_nso
from .nstool import Nstool
from .package import ImportFailure, Package, safe_component


@dataclass(frozen=True)
class ImportOptions:
    source: Path
    output: Path
    keys: Path
    nstool: Path
    update: Path | None = None
    work_dir: Path | None = None
    title_id: int = NABBIT_TITLE_ID
    timeout: float = 600
    tickets: tuple[Path, ...] = ()


def new_workspace(requested: Path | None) -> Path:
    if requested is not None:
        path = Path(requested).absolute()
        path.mkdir(mode=0o700)
        return path.resolve(strict=True)
    raw = os.environ.get("TMPDIR")
    if not raw:
        raise ImportFailure("configure TMPDIR or supply a new --work-dir")
    base = Path(raw)
    if not base.is_absolute():
        raise ImportFailure("TMPDIR must be absolute")
    try:
        base.mkdir(mode=0o700)
    except FileExistsError:
        pass
    info = base.lstat()
    if (
        not stat.S_ISDIR(info.st_mode)
        or getattr(info, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT
    ):
        raise ImportFailure("TMPDIR must be a real directory")
    if os.name != "nt" and (info.st_uid != os.getuid() or stat.S_IMODE(info.st_mode) != 0o700):
        raise ImportFailure("TMPDIR must be owned by the current user with mode 0700")
    return Path(tempfile.mkdtemp(prefix="nabbit-import-", dir=base))


def read_small(path: Path, limit: int) -> bytes:
    with path.open("rb") as source:
        data = source.read(limit + 1)
    if len(data) > limit:
        raise ImportFailure("extracted metadata exceeds its size limit")
    return data


def check_tree(root: Path) -> tuple[int, int]:
    count, total = 0, 0
    pending = [root]
    while pending:
        directory = pending.pop()
        info = directory.lstat()
        if (
            not stat.S_ISDIR(info.st_mode)
            or getattr(info, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT
        ):
            raise ImportFailure("extracted tree contains a link or non-directory")
        names = set()
        for path in directory.iterdir():
            if not safe_component(path.name) or path.name.casefold() in names:
                raise ImportFailure("extracted tree has unsafe or conflicting filenames")
            names.add(path.name.casefold())
            info = path.lstat()
            if getattr(info, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT:
                raise ImportFailure("extracted tree contains a reparse point")
            if stat.S_ISDIR(info.st_mode):
                pending.append(path)
            elif stat.S_ISREG(info.st_mode):
                total += info.st_size
            else:
                raise ImportFailure("extracted tree contains a link or special file")
            count += 1
            if count > 1000000 or total > 64 * 1024**3:
                raise ImportFailure("extracted tree exceeds the import limits")
    return count, total


class Inventory:
    def __init__(self, package: Package, root: Path, backend, external_tickets: tuple[Path, ...]):
        self.package, self.root, self.backend = package, root, backend
        root.mkdir(mode=0o700)
        self.cache = {}
        self.records = []
        tickets = list(external_tickets)
        for name, entry in package.entries.items():
            if re.fullmatch(r"[0-9a-f]{32}\.tik", name):
                path = root / name
                package.copy(entry, path, limit=64 * 1024)
                tickets.append(path)
        self.tickets = tuple(tickets)
        metadata = [
            name for name in package.entries if re.fullmatch(r"[0-9a-f]{32}\.cnmt\.nca", name)
        ]
        if not metadata or len(metadata) > 64:
            raise ImportFailure("expected 1 to 64 standard-named .cnmt.nca entries")
        for i, name in enumerate(sorted(metadata)):
            source = self.copy_nca(name, limit=16 * 1024 * 1024)
            destination = root / f"meta-{i}"
            backend.extract(source, destination, tickets=self.tickets)
            check_tree(destination)
            files = list(destination.rglob("*.cnmt"))
            if len(files) != 1 or not files[0].is_file():
                raise ImportFailure("metadata NCA must contain exactly one CNMT file")
            data = read_small(files[0], 4 * 1024 * 1024)
            if len(data) > 0xC and data[0xC] not in (APPLICATION, PATCH):
                continue
            self.records.append(parse_cnmt(data))

    def copy_nca(
        self, name: str, *, content: Content | None = None, limit: int = 64 * 1024**3
    ) -> Path:
        if name not in self.package.entries:
            raise ImportFailure("container is missing an NCA referenced by CNMT")
        if name not in self.cache:
            destination = self.root / name
            digest = self.package.copy(
                self.package.entries[name],
                destination,
                limit=limit,
                size=content.size if content else None,
                digest=content.digest if content else None,
            )
            if digest[:32] != name[:32]:
                raise ImportFailure("NCA filename does not match its content ID")
            self.cache[name] = (destination, digest)
        destination, digest = self.cache[name]
        if content and (digest != content.digest or destination.stat().st_size != content.size):
            raise ImportFailure("cached NCA does not match selected content metadata")
        return destination

    def content_file(self, content: Content) -> Path:
        return self.copy_nca(content.content_id + ".nca", content=content)


def validate_program(program: Path) -> tuple[list[dict], dict, dict]:
    check_tree(program)
    exefs, romfs = program / "0", program / "1"
    if not exefs.is_dir() or not romfs.is_dir():
        raise ImportFailure("Program NCA did not produce ExeFS partition 0 and RomFS partition 1")
    for name in ("main", "main.npdm", "rtld", "sdk"):
        if not (exefs / name).is_file():
            raise ImportFailure(f"Program ExeFS is missing {name}")
    try:
        process = inspect_npdm(read_small(exefs / "main.npdm", 1024 * 1024))
        modules = []
        for path in sorted(exefs.iterdir()):
            if re.fullmatch(r"main|sdk|rtld|subsdk[0-9]+", path.name):
                nso = parse_nso(read_small(path, 256 * 1024 * 1024))
                modules.append({"file": path.name, **nso.report()})
    except FormatError as error:
        raise ImportFailure(f"extracted program validation failed: {error}") from error
    count, size = check_tree(romfs)
    if count == 0:
        raise ImportFailure("Program RomFS is empty")
    return modules, process, {"entries": count, "bytes": size}


def publish(payload: Path, destination: Path, manifest: dict) -> None:
    # Reserve the output exclusively and write the completion record last
    destination.mkdir(mode=0o700)
    marker = destination / ".import-incomplete"
    marker.write_text("Import incomplete; do not use this directory\n", encoding="utf-8")
    for source in payload.iterdir():
        target = destination / source.name
        if source.is_dir():
            shutil.copytree(source, target)
        else:
            with source.open("rb") as reader, target.open("xb") as writer:
                shutil.copyfileobj(reader, writer, 1024 * 1024)
    with (destination / "import.json").open("x", encoding="utf-8", newline="\n") as output:
        output.write(json.dumps(manifest, ensure_ascii=False, indent=2) + "\n")
    marker.unlink()


def import_game(
    options: ImportOptions, backend_factory=Nstool, progress=lambda message: None
) -> dict:
    output = Path(options.output).absolute()
    if os.path.lexists(output):
        raise ImportFailure("output already exists; choose a new directory")
    if not output.parent.is_dir():
        raise ImportFailure("output parent directory does not exist")
    keys = Path(options.keys).resolve(strict=True)
    tool = Path(options.nstool).resolve(strict=True)
    if not keys.is_file() or not tool.is_file():
        raise ImportFailure("keyset and NSTool must be regular files")
    tickets = tuple(Path(p).resolve(strict=True) for p in options.tickets)
    if any(not p.is_file() or p.stat().st_size > 64 * 1024 for p in tickets):
        raise ImportFailure("external ticket must be a regular file no larger than 64 KiB")
    if not 0 <= options.title_id < 1 << 64:
        raise ImportFailure("title ID is outside the 64-bit range")
    work = new_workspace(options.work_dir)
    progress(f"Scratch directory: {work}")
    backend = backend_factory([str(tool)], keys, work, options.timeout)
    backend.check_version()
    with ExitStack() as stack:
        base_package = stack.enter_context(Package(options.source))
        progress("Reading base content metadata")
        base_inventory = Inventory(base_package, work / "base", backend, tickets)
        base = select_base(base_inventory.records, options.title_id)
        update_inventory = base_inventory
        if options.update is not None:
            update_package = stack.enter_context(Package(options.update))
            progress("Reading update content metadata")
            update_inventory = Inventory(update_package, work / "update", backend, tickets)
        patch = select_patch(update_inventory.records, base, options.update is not None)
        effective = patch if patch is not None else base
        active_inventory = update_inventory if patch is not None else base_inventory
        base_program = base.content(PROGRAM)
        selected_program = effective.content(PROGRAM)
        base_file = base_inventory.content_file(base_program)
        selected_file = active_inventory.content_file(selected_program)
        all_tickets = tuple(dict.fromkeys(base_inventory.tickets + active_inventory.tickets))
        progress("Extracting the selected Program NCA")
        program = work / "program"
        backend.extract(
            selected_file, program, tickets=all_tickets, base=base_file if patch else None
        )
        modules, process, romfs = validate_program(program)
        payload = work / "payload"
        payload.mkdir(mode=0o700)
        (program / "0").rename(payload / "exefs")
        (program / "1").rename(payload / "romfs")
        control = effective.content(CONTROL)
        control_inventory = active_inventory
        if control is None:
            control, control_inventory = base.content(CONTROL), base_inventory
        display_version = None
        if control is not None:
            control_file = control_inventory.content_file(control)
            destination = work / "control"
            backend.extract(control_file, destination, tickets=all_tickets)
            check_tree(destination)
            nacp_path = destination / "0" / "control.nacp"
            if not nacp_path.is_file():
                raise ImportFailure("Control NCA is missing control.nacp")
            nacp = read_small(nacp_path, 0x4000)
            if len(nacp) != 0x4000:
                raise ImportFailure("control.nacp has an unsupported size")
            display_version = nacp[0x3060:0x3070].split(b"\0", 1)[0].decode("utf-8", "replace")
            (payload / "control.nacp").write_bytes(nacp)
        manifest = {
            "schema_version": 1,
            "import_complete": True,
            "game_support": "unverified",
            "title_id": f"{base.title_id:016x}",
            "base_version": base.version,
            "effective_version": effective.version,
            "display_version": display_version,
            "patch_title_id": f"{patch.title_id:016x}" if patch else None,
            "backend": {"name": "NSTool", "version": backend.version},
            "sources": [
                {
                    "name": inventory.package.path.name,
                    "format": inventory.package.kind,
                    "size": inventory.package.size,
                }
                for inventory in dict.fromkeys((base_inventory, active_inventory))
            ],
            "contents": {
                "base_program": base_program.digest,
                "program": selected_program.digest,
                "control": control.digest if control else None,
            },
            "process": process,
            "modules": modules,
            "romfs": romfs,
        }
    check_tree(payload)
    progress("Publishing validated files to a new output directory")
    publish(payload, output, manifest)
    return manifest
