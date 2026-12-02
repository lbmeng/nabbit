"""Compare handwritten NEON fixtures in native generated code and Unicorn."""

import argparse
import ctypes
import os
from pathlib import Path
import random
import struct
import subprocess
import sys
import tempfile

import unicorn
from unicorn import arm_const as arm


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--backend", type=Path, required=True)
    parser.add_argument("--clang", required=True)
    parser.add_argument("--objcopy", required=True)
    args = parser.parse_args()
    sys.path.insert(0, str(args.backend.resolve() / "tools"))
    from neon import Neon

    instructions = []
    for operation in ("vceq", "vcge", "vcgt", "vcle", "vclt", "vabs", "vneg"):
        for destination, source in (("d0", "d1"), ("q0", "q1"), ("d17", "d17"), ("q9", "q9")):
            immediate = ", #0" if operation.startswith("vc") else ""
            instructions.append(f"{operation}.f32 {destination}, {source}{immediate}")
    for operation in ("vtbl", "vtbx"):
        for count in range(1, 5):
            table = ", ".join(f"d{index}" for index in range(count))
            instructions.append(f"{operation}.8 d0, {{{table}}}, d4")
        instructions.append(f"{operation}.8 d23, {{d8, d9}}, d18")
    instructions += ["vrev64.8 q0, q1", "vrev32.16 d17, d18", "vrev16.8 q9, q9"]

    with tempfile.TemporaryDirectory(prefix="nabbit-neon-") as temporary:
        directory = Path(temporary)
        assembly = directory / "fixture.s"
        assembly.write_text(
            ".syntax unified\n.arm\n.fpu neon\n.text\n" + "\n".join(instructions) + "\n",
            encoding="utf-8",
        )
        subprocess.run(
            [
                args.clang,
                "--target=armv7-none-eabi",
                "-c",
                str(assembly),
                "-o",
                str(directory / "fixture.o"),
            ],
            check=True,
        )
        subprocess.run(
            [
                args.objcopy,
                "-O",
                "binary",
                "--only-section=.text",
                str(directory / "fixture.o"),
                str(directory / "fixture.bin"),
            ],
            check=True,
        )
        code = (directory / "fixture.bin").read_bytes()
        if len(code) != 4 * len(instructions):
            raise AssertionError("assembler emitted an unexpected fixture length")
        lines = [
            '#include "cpu.h"',
            '#include "neon_rt.h"',
            "#ifdef _WIN32",
            "__declspec(dllexport)",
            "#endif",
            "void run(unsigned index, Cpu *c) { switch (index) {",
        ]
        for index, (word,) in enumerate(struct.iter_unpack("<I", code)):
            lines.append(f"case {index}: {{ {Neon().dp(word, 0x1000 + 4 * index)} }} break;")
        lines += ["} }", ""]
        source = directory / "fixture.c"
        source.write_text("\n".join(lines), encoding="utf-8")
        library = directory / ("fixture.dll" if os.name == "nt" else "fixture.so")
        flags = [] if os.name == "nt" else ["-fPIC"]
        subprocess.run(
            [
                args.clang,
                "-shared",
                *flags,
                "-O1",
                "-fno-strict-aliasing",
                "-ffp-contract=off",
                "-I",
                str(args.backend / "runtime"),
                str(source),
                "-o",
                str(library),
            ],
            check=True,
        )
        native = ctypes.CDLL(str(library))
        native.run.argtypes = [ctypes.c_uint, ctypes.c_void_p]
        native.run.restype = None
        reference = unicorn.Uc(unicorn.UC_ARCH_ARM, unicorn.UC_MODE_ARM)
        reference.ctl_set_cpu_model(arm.UC_CPU_ARM_MAX)
        reference.mem_map(0x1000, 0x1000)
        reference.mem_write(0x1000, code)
        reference.reg_write(arm.UC_ARM_REG_C1_C0_2, 0xF << 20)
        reference.reg_write(arm.UC_ARM_REG_FPEXC, 0x40000000)
        rng = random.Random(1979)
        edges = [
            0,
            0x80000000,
            0x3F800000,
            0xBF800000,
            0x7F800000,
            0xFF800000,
            1,
            0x80000001,
            0x7FC12345,
            0xFFC12345,
            0x7F7FFFFF,
            0xFF7FFFFF,
        ]
        allocation = ctypes.create_string_buffer(512 + 15)
        address = (ctypes.addressof(allocation) + 15) & ~15
        for index, instruction in enumerate(instructions):
            for vector in range(128):
                lanes = [
                    rng.choice(edges) if vector < 64 else rng.getrandbits(32) for _ in range(64)
                ]
                registers = struct.pack("<64I", *lanes)
                state = bytearray(512)
                state[256:] = registers
                ctypes.memmove(address, bytes(state), 512)
                reference.reg_write(arm.UC_ARM_REG_FPSCR, 0)
                for register, (value,) in enumerate(struct.iter_unpack("<Q", registers)):
                    reference.reg_write(arm.UC_ARM_REG_D0 + register, value)
                reference.emu_start(0x1000 + 4 * index, 0x1004 + 4 * index, count=1)
                native.run(index, address)
                actual = ctypes.string_at(address + 256, 256)
                expected = struct.pack(
                    "<32Q", *[reference.reg_read(arm.UC_ARM_REG_D0 + i) for i in range(32)]
                )
                if actual != expected:
                    raise AssertionError(f"{instruction}, vector {vector}: register file mismatch")
        # Windows keeps loaded DLLs open until explicitly unloaded
        if os.name == "nt":
            kernel = ctypes.WinDLL("kernel32", use_last_error=True)
            kernel.FreeLibrary.argtypes = [ctypes.c_void_p]
            kernel.FreeLibrary.restype = ctypes.c_int
            if not kernel.FreeLibrary(native._handle):
                raise ctypes.WinError(ctypes.get_last_error())
        print(
            f"{len(instructions)} handwritten instructions, {len(instructions) * 128} vectors passed"
        )


if __name__ == "__main__":
    main()
