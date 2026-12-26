"""Translate the user's AArch32 modules and prepare their relocated memory images."""

import argparse
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import sys

if __name__ == "__main__":
    sys.path.insert(0, str(Path(__file__).resolve().parent))

from nabbit_tools.elf32 import inspect_aarch32
from nabbit_tools.nso import FormatError, inspect_npdm, parse_nso


BASES = {"main": 0x200000, "sdk": 0x2400000}


def apply_relocations(module, metadata, base, symbols):
    image = bytearray(module.image)
    for table in metadata["relocations"]:
        explicit = table["encoding"] == "RELA"
        width = 12 if explicit else 8
        for index in range(table["count"]):
            position = table["address"] + index * width
            offset, info = struct.unpack_from("<II", module.image, position)
            kind, symbol_index = info & 0xFF, info >> 8
            if kind == 0:
                continue
            if kind not in (2, 21, 22, 23):
                raise FormatError(f"unsupported relocation type {kind}")
            addend = struct.unpack_from("<i", module.image, position + 8 if explicit else offset)[0]
            if kind == 22 and not explicit:
                # REL jump slots initially contain the lazy binding trampoline
                addend = 0
            if kind == 23:
                if symbol_index:
                    raise FormatError("symbol-bearing relative relocation is unsupported")
                value = base + addend
            else:
                symbol, binding, section, address, _ = module.syms[symbol_index]
                if section == 0xFFF2:
                    raise FormatError("common symbols need explicit storage allocation")
                if section:
                    value = address if section == 0xFFF1 else base + address
                elif symbol in symbols:
                    value = symbols[symbol][0]
                elif binding >> 4 == 2 or not symbol:
                    value = 0
                else:
                    raise FormatError(f"unresolved strong import: {symbol}")
                value += addend
            struct.pack_into("<I", image, offset, value & 0xFFFFFFFF)
    return bytes(image)


def write_changed(path, data):
    if not path.exists() or path.read_bytes() != data:
        path.write_bytes(data)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game", type=Path, required=True)
    parser.add_argument("--backend", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    exefs = args.game.resolve() / "exefs"
    if inspect_npdm((exefs / "main.npdm").read_bytes())["architecture"] != "aarch32":
        raise FormatError("game compilation requires an AArch32 NPDM")
    if any(exefs.glob("subsdk*")):
        raise FormatError("additional modules need an explicit load layout")
    args.output.mkdir(parents=True, exist_ok=True)
    inputs = [exefs / name for name in ("main", "sdk", "main.npdm")]
    inputs.append(args.game.resolve() / "control.nacp")
    inputs += [
        args.backend / "tools" / name
        for name in ("gen.py", "lifter.py", "neon.py", "nso.py", "a32_callbacks.py")
    ]
    inputs += [Path(__file__)]
    host_symbols = Path(__file__).resolve().parents[1] / "src/game/hle_symbols.txt"
    inputs.append(host_symbols)
    fingerprint = [hashlib.sha256(path.read_bytes()).hexdigest() for path in inputs]
    manifest = args.output / "recompile.json"
    if manifest.exists():
        try:
            previous = json.loads(manifest.read_text(encoding="utf-8"))
        except (ValueError, OSError):
            previous = {}
        outputs = previous.get("outputs", [])
        if (
            previous.get("inputs_sha256") == fingerprint
            and outputs
            and all((args.output / path).is_file() for path in outputs)
        ):
            print("Game recompiler inputs unchanged")
            return
    sys.path.insert(0, str(args.backend.resolve() / "tools"))
    from nso import Nso

    modules, symbols, metadata_by_name = {}, {}, {}
    for name, base in BASES.items():
        raw = (exefs / name).read_bytes()
        metadata = inspect_aarch32(parse_nso(raw))
        metadata_by_name[name] = metadata
        if metadata["thumb_seed_count"]:
            raise FormatError("Thumb function symbols are not supported by this recompiler")
        module = Nso(exefs / name)
        if base + module.size > (0x2400000 if name == "main" else 0x3000000):
            raise FormatError("module does not fit the static guest load layout")
        modules[name] = module
        for entry in metadata["exports"]:
            symbol, section, value, binding = (
                entry[key] for key in ("name", "section", "value", "binding")
            )
            if section == 0xFFF2:
                raise FormatError("common symbols need explicit storage allocation")
            if symbol:
                address = value if section == 0xFFF1 else base + value
                previous = symbols.get(symbol)
                # Resolve imports in load order; module-local definitions stay local
                if previous is None or previous[1] == 2 and binding == 1:
                    symbols[symbol] = (address, binding)
    layouts, report = (
        [],
        {
            "schema_version": 1,
            "execution": "static-only",
            "modules": [],
            "inputs_sha256": fingerprint,
        },
    )
    for name, module in modules.items():
        base = BASES[name]
        image = apply_relocations(module, metadata_by_name[name], base, symbols)
        write_changed(args.output / f"{name}.bin", image)
        init = base + module.dyn[12] if module.dyn.get(12) else 0
        layouts.append((name, base, len(image), init, hashlib.sha256(image).digest(), module))
        subprocess.run(
            [
                sys.executable,
                "-B",
                str(args.backend / "tools/gen.py"),
                name,
                str(exefs / name),
                hex(base),
                str(args.output / name),
                "--hle",
                str(host_symbols),
                "--stats",
            ],
            check=True,
        )
        report["modules"].append(
            {
                "name": name,
                "base": base,
                "size": len(image),
                "build_id": module.build_id,
                "image_sha256": hashlib.sha256(image).hexdigest(),
            }
        )
    start = symbols.get("_ZN2nn4init5StartEjjPFvvES2_")
    if start is None:
        raise FormatError("SDK startup symbol is absent")
    lines = [
        "/* Generated locally from the user's module metadata */",
        "#pragma once",
        "#include <stdint.h>",
        "typedef struct { const char *name; uint32_t base, size, init; unsigned char digest[32]; uint32_t text_off, ro_off, data_off; } GameModule;",
        "static const GameModule game_modules[] = {",
    ]
    for name, base, size, init, digest, module in layouts:
        values = ", ".join(f"0x{value:02x}" for value in digest)
        lines.append(
            f'    {{"{name}", 0x{base:x}u, 0x{size:x}u, 0x{init:x}u, {{{values}}}, '
            f"0x{module.text[0]:x}u, 0x{module.rodata[0]:x}u, 0x{module.data[0]:x}u}},"
        )
    npdm = (exefs / "main.npdm").read_bytes()
    control = (args.game.resolve() / "control.nacp").read_bytes()
    if len(control) < 0x3070:
        raise FormatError("control metadata has no display version field")
    version = control[0x3060:0x3070].split(b"\0", 1)[0].decode("ascii")
    attach_event = symbols[
        "_ZN2nn2os33AttachReadableHandleToSystemEventEPNS0_15SystemEventTypeEjbNS0_14EventClearModeE"
    ][0]
    lines += [
        "};",
        f"#define GAME_ATTACH_READABLE_EVENT 0x{attach_event:x}u",
        f"#define GAME_START 0x{start[0]:x}u",
        f"#define GAME_STACK_SIZE 0x{struct.unpack_from('<I', npdm, 0x1C)[0]:x}u",
        f"#define GAME_THREAD_PRIORITY {npdm[0xE]}",
        f"#define GAME_DISPLAY_VERSION {json.dumps(version)}",
        "",
    ]
    write_changed(args.output / "game_layout.h", "\n".join(lines).encode("utf-8"))
    report["outputs"] = ["game_layout.h", "main.bin", "sdk.bin"]
    report["outputs"] += [
        str(path.relative_to(args.output)).replace("\\", "/")
        for name in BASES
        for path in sorted((args.output / name).glob("*"))
        if path.is_file()
    ]
    write_changed(
        args.output / "recompile.json", (json.dumps(report, indent=2) + "\n").encode("utf-8")
    )


if __name__ == "__main__":
    try:
        main()
    except (FormatError, OSError, subprocess.CalledProcessError) as error:
        print(f"recompile: {error}", file=sys.stderr)
        raise SystemExit(1)
