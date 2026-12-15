# A2EX executable format

A2EX is the ATL2S executable container used by HYPER's initial userspace loader. In the current implementation, an A2EX file consists of a fixed 64-byte header followed immediately by an ELF executable payload.

This document describes the implementation in `formats/A2EX/` and its use for **HYPER x86-64 applications**. The packer has an i386 architecture option in its source, but that does not constitute a documented or supported SQUARE workflow here.

## Current format

| Field | Current value |
| --- | --- |
| Magic | ASCII `A2EX` |
| Format version | 1.0 |
| Header size | 64 bytes |
| HYPER architecture ID | 2 (`X86_64`) |
| ABI version | 1 |
| Flags | 0 |
| Payload offset | 64 |
| Payload | Little-endian ELF64, x86-64 |
| Checksums | CRC32C for header and payload |

The header is packed and contains:

| Offset | Size | Field |
| ---: | ---: | --- |
| 0 | 4 | Magic |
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

All multibyte fields are encoded little-endian. The header checksum is calculated over the complete 64-byte header after setting the header checksum field to zero. The payload checksum covers the entire ELF payload.

## ELF payload restrictions

The current validator accepts a narrow executable subset:

- ELF64 for HYPER, with little-endian encoding.
- ELF type `ET_EXEC`.
- ELF machine `EM_X86_64`.
- A valid ELF header and complete program-header table.
- No `PT_DYNAMIC` segment.
- No `PT_INTERP` segment.

In practice, build applications as freestanding, statically linked executables. Dynamic linking, an external ELF interpreter, and a conventional hosted C++ runtime are not supported by this initial loader.

Passing validation confirms that the container and the validator's structural checks are satisfied. It does not prove that the program uses supported syscalls correctly, stays within all runtime limits, or is safe to execute.

## Build the utilities

From the repository root:

```bash
make -C formats/A2EX
```

Outputs:

```text
formats/A2EX/build/
├── a2ex-pack
└── a2ex-inspect
```

The Makefile uses a C++17 compiler. Override `CXX` or `CXXFLAGS` when needed:

```bash
make -C formats/A2EX CXX=g++
```

## Package an application

```bash
formats/A2EX/build/a2ex-pack --arch hyper app.elf app.a2ex
```

The packer validates the input ELF against the selected architecture before writing the container. For HYPER, use `--arch hyper`.

## Inspect and validate a package

```bash
formats/A2EX/build/a2ex-inspect app.a2ex
```

The inspector prints the header fields and reports whether the A2EX container, checksums, and supported ELF structure pass validation. It exits with status 0 on success and a nonzero status on failure.

## Implementation files

- `include/a2ex/a2ex.hpp`: public header, constants, structures, and validation declarations.
- `core/a2ex.cpp`: CRC32C and validation implementation.
- `tools/a2ex-pack.cpp`: ELF-to-A2EX packer.
- `tools/a2ex-inspect.cpp`: package inspector.

## Stability

A2EX 1.0 is an early implementation, not a frozen long-term ABI. Header fields, loader restrictions, and application expectations may change alongside HYPER. Keep generated applications and test images tied to the HYPER revision they were built for.
