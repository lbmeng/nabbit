# Testing Nabbit

## Automated checks

Use the [build guide](building.md#rom-free-builds) to configure and build
a test tree. List its registered tests with `ctest -N`. The list depends
on the target, options and available dependencies.

```sh
ctest --test-dir build/tools -N
```

Run only the commands for directories you configured. Enabling
`NABBIT_NSTOOL_EXECUTABLE` adds real-backend tests using synthetic inputs.
Missing dependencies or extraction errors fail those tests.

### Format and import coverage

Selected tests in the tools build include the following.

| CTest name | Coverage |
| --- | --- |
| `nso-inspection` | NSO/LZ4/NPDM, malformed inputs, CLI metadata |
| `package-reading` | NSP/XCI bounds, hashes, names, streaming copies |
| `content-selection` | CNMT content and base/patch matching |
| `nstool-adapter` | Backend version, arguments, timeouts, errors |
| `game-import` | Import flow, output protection, incomplete markers |
| `backend-download` | Pinned download verification and archive layout |
| `encrypted-game-import` | Optional real-backend encrypted package imports |
| `elf32-inspection` | MOD0/ELF32 symbols, relocations, entry hints, mapping limits |

The [Linux job](../.github/workflows/build.yml) checks source
[formatting and lint](building.md#source-style-checks) separately from CTest.
It covers both platforms' code. The style step trusts only the mounted
checkout for its Git commands. A probe simulates a different owner and
requires Git to find tracked C and Python files before running the
formatters.
The Windows and Linux tool jobs use Ninja with LLVM-MinGW and Clang 21
respectively. Both jobs use official NSTool binaries for synthetic imports.
