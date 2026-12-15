# A2EX Format and Host Tools

## Purpose

A2EX is the ATL2S executable container used by HYPER's initial userspace loader. The current package is a fixed 64-byte header followed by an ELF payload. It is a container format, not a new CPU instruction format.

The documented and supported workflow in this repository is for HYPER x86-64 applications. An i386 architecture identifier in tooling does not prove that SQUARE has a compatible executable loader.

## Package layout

```text
+-----------------------------+
| 64-byte A2EX header         |
+-----------------------------+
| ELF payload                 |
+-----------------------------+
```

Header fields are little-endian:

| Offset | Size | Field |
|---:|---:|---|
| 0 | 4 | Magic: `A2EX` |
| 4 | 2 | Major version |
| 6 | 2 | Minor version |
| 8 | 4 | Header size |
| 12 | 2 | Architecture |
| 14 | 2 | ABI version |
| 16 | 4 | Flags |
| 20 | 8 | Payload offset |
| 28 | 8 | Payload size |
| 36 | 4 | Payload CRC32C |
| 40 | 4 | Header CRC32C |
| 44 | 20 | Reserved |

For HYPER, the current values are version 1.0, header size 64, architecture ID 2 (x86-64), ABI version 1, flags 0, and payload offset 64. The header checksum is computed with its own checksum field zeroed.

## Current ELF restrictions

The current HYPER validation path accepts a narrow static ELF64 subset:

- Little-endian ELF64.
- `ET_EXEC`.
- `EM_X86_64`.
- Valid ELF and program-header tables.
- No `PT_DYNAMIC`.
- No `PT_INTERP`.

Dynamic linking, external interpreters, and a hosted C++ runtime are not supported by this initial loader.

## Build

From the repository root:

```bash
make -C formats/A2EX
```

Outputs:

- `formats/A2EX/build/a2ex-pack`
- `formats/A2EX/build/a2ex-inspect`

## Package and inspect

```bash
formats/A2EX/build/a2ex-pack --arch hyper input.elf output.a2ex
formats/A2EX/build/a2ex-inspect output.a2ex
```

The packer validates the input before writing the container. The inspector reports header and validation information. Passing validation is not proof that the application is safe or compatible with every runtime behavior.

## Source files

- `formats/A2EX/include/a2ex/a2ex.hpp`: structures and declarations.
- `formats/A2EX/core/a2ex.cpp`: CRC32C and validation.
- `formats/A2EX/tools/a2ex-pack.cpp`: packer.
- `formats/A2EX/tools/a2ex-inspect.cpp`: inspector.

A2EX 1.0 is experimental. Keep packer, inspector, and kernel loader changes coordinated.
