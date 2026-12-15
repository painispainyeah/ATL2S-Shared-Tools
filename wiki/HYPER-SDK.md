# HYPER Userspace SDK

## Scope

This guide covers the experimental Ring 3 examples in `SDK/examples/` and the initial HYPER syscall interface. It does not describe a Linux or Windows application environment and is not a SQUARE SDK.

## Execution model

HYPER applications are freestanding x86-64 programs packaged as A2EX files. The current loader accepts a restricted static ELF64 executable.

Applications use the `int $0x80` syscall gate:

- `RAX`: syscall number and return value.
- `RDI`: first argument.
- `RSI`: second argument.
- `RDX`: third argument.

A typical inline wrapper is shown in the existing [SDK guide](../documentation/HYPER-SDK.md). Prefer the example sources as the authoritative reference for a particular revision.

## Current syscall table

| Number | Operation |
|---:|---|
| 0 | Exit |
| 1 | Write terminal |
| 2 | Read keyboard |
| 3 | Read A2FS file |
| 4 | Write A2FS file |
| 5 | Set terminal cursor |
| 6 | Clear terminal |
| 7 | Get terminal columns |
| 8 | Get terminal rows |

The table is experimental. Validate argument widths, pointer rules, error conventions, and behavior against the kernel syscall handler before depending on them.

## Build assumptions

The examples use freestanding compiler/linker settings. Common flags include:

- `-ffreestanding`
- `-fno-exceptions`
- `-fno-rtti`
- `-fno-stack-protector`
- `-fno-pic` and `-fno-pie`
- `-mno-red-zone`
- `-nostdlib` and `-static` at link time

Exact flags vary by example. Follow the relevant Makefile.

## Examples

### hello

Minimal Ring 3 test application that writes a message and exits.

### editor

A small terminal editor using keyboard input, cursor positioning, terminal dimensions, and A2FS file read/write calls. It has a fixed 4096-byte document buffer and is intended as an SDK demonstration, not a full editor.

### a2cc

An experimental native compiler attempt for a restricted C++ subset. It is not ISO C++ complete and does not provide a standard library or conventional runtime. It is unsafe for normal project builds and should be treated as an isolated experiment only.

### a2cc-workaround

A test harness/workaround around the compiler experiment. It does not make A2CC production-ready or remove the risk of corrupting source or compiler files.

## Package an example

Build the A2EX utilities first:

```bash
make -C formats/A2EX
```

Build the hello example and package its ELF:

```bash
make -C SDK/examples/hello
formats/A2EX/build/a2ex-pack --arch hyper \
  SDK/examples/hello/hello-hyper.elf \
  SDK/examples/hello/hello-hyper.a2ex
```

Use the package/install instructions in the repository documentation and the HYPER A2FS host-tool guide to place the package into a test image.

## ABI warnings

No stable libc, hosted C++ runtime, dynamic linker, or general-purpose application ABI is provided. User programs are experimental and may expose kernel defects. Keep SDK examples synchronized with HYPER's syscall implementation.
