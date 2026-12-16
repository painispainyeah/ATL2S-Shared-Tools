# ATL2S Shared Tools

**Shared development tools, format utilities, and userspace examples for the ATL2S operating-system family.**

This repository contains supporting code used alongside the ATL2S operating-system repositories. It currently documents and targets **ATL2S HYPER only**. SQUARE support is not part of the current documented toolchain, even where a format or utility contains an architecture identifier for i386.

> **Development status:** Experimental. These tools and interfaces are evolving with HYPER. Treat generated images and executables as development artifacts, not production-ready software.

## Relationship to the ATL2S family

- [ATL2S HYPER](https://github.com/painispainyeah/ATL2S-HYPER) is the 64-bit x86-64 UEFI edition and the only supported target covered by this repository's current documentation.
- [ATL2S SQUARE](https://github.com/painispainyeah/ATL2S-SQUARE) is a separate 32-bit BIOS edition. SQUARE-specific workflows are intentionally out of scope for now.

The shared tools are maintained separately so that host-side utilities, executable-format code, and userspace examples do not have to live inside the kernel repository.

## Contents

| Directory / file | Purpose |
| --- | --- |
| `formats/A2EX/` | A2EX executable packer, inspector, and shared validation code |
| `formats/A2FS/host/` | Host-side A2FS image utility |
| `SDK/examples/` | HYPER Ring 3 application and compiler examples |
| `SDK/apps/ashell/` | Windows 2000-inspired HYPER graphical desktop shell |
| `tools/a2fs-unlink-src.cpp` | Narrow, image-specific A2FS recovery utility |
| `boot-contract.md` | Early boot handoff notes for the ATL2S editions |

See the [documentation index](documentation/README.md) for build instructions, command references, format notes, and known limitations.

## Quick start

### 1. Get the repositories

The A2FS host utility currently compiles against the on-disk A2FS implementation in the HYPER source tree. The expected local layout is:

```text
workspace/
├── HYPER/                    # ATL2S-HYPER checkout
└── ATL2S-Shared-Tools/        # this repository
```

For example:

```bash
git clone https://github.com/painispainyeah/ATL2S-HYPER.git HYPER
git clone https://github.com/painispainyeah/ATL2S-Shared-Tools.git ATL2S-Shared-Tools
```

### 2. Build the A2EX utilities

From the shared-tools repository root:

```bash
make -C formats/A2EX
```

This produces:

- `formats/A2EX/build/a2ex-pack`
- `formats/A2EX/build/a2ex-inspect`

Package a HYPER ELF64 executable:

```bash
formats/A2EX/build/a2ex-pack --arch hyper input.elf output.a2ex
formats/A2EX/build/a2ex-inspect output.a2ex
```

The input must be a supported, statically linked x86-64 ELF executable. See [A2EX documentation](documentation/A2EX.md).

### 3. Build the A2FS host utility

With the sibling `HYPER/` checkout in place:

```bash
make -C formats/A2FS/host
```

The executable is created at `formats/A2FS/host/build/a2fs-tool`. It can list, create directories in, import files into, extract files from, and remove entries from an A2FS image. Read the [A2FS host-tool guide](documentation/A2FS-HOST-TOOLS.md) before modifying an image.

### 4. Build a HYPER example

For example, build and package the Hello World application:

```bash
make -C formats/A2EX
make -C SDK/examples/hello
```

The Hello World Makefile builds an ELF file. To produce an A2EX package, use an example's `package` target where provided, or invoke `a2ex-pack` directly:

```bash
formats/A2EX/build/a2ex-pack --arch hyper \
  SDK/examples/hello/hello-hyper.elf \
  SDK/examples/hello/hello-hyper.a2ex
```

See the [HYPER SDK notes](documentation/HYPER-SDK.md) for the syscall interface, build assumptions, and example-specific limitations.

## Important limitations

- HYPER is the first graphical A-Shell target; SQUARE support is planned but requires an i386 graphics backend.
- A2EX currently wraps a static ELF executable; it is not a dynamic-linking format or a complete application ABI.
- The A2FS host utility edits filesystem images directly. Back up images before using mutating commands.
- `tools/a2fs-unlink-src.cpp` is a narrowly targeted recovery program with hard-coded structural checks. It is not a general-purpose filesystem repair tool.
- The boot contract is a prototype and may change with the kernel and bootloader.

## License

This repository is distributed under the GNU General Public License v3.0. See [LICENSE](LICENSE). Third-party components, if added, must retain their own license and attribution notices.


## Wiki

The [Shared Tools wiki](wiki/Home.md) documents A2EX, A2FS host utilities, the HYPER SDK, and experimental tools. Its current scope remains HYPER-only.
