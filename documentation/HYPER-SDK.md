# HYPER userspace development notes

This guide covers the Ring 3 examples in `SDK/examples/` and the initial syscall interface they use. It is specific to ATL2S HYPER's current x86-64 implementation.

The examples are freestanding programs. They do not target Linux, Windows, or a hosted C++ runtime.

## Execution model

HYPER's initial userspace path runs x86-64 applications in Ring 3. Applications are packaged as A2EX files containing supported static ELF64 executables.

The examples use the `int $0x80` syscall gate. The syscall number is passed in `RAX`; arguments are passed in `RDI`, `RSI`, and `RDX`. The return value is in `RAX`.

A typical wrapper is:

```cpp
extern "C" long a2syscall(
    unsigned long number,
    unsigned long arg1,
    unsigned long arg2,
    unsigned long arg3
) {
    register unsigned long rax asm("rax") = number;
    register unsigned long rdi asm("rdi") = arg1;
    register unsigned long rsi asm("rsi") = arg2;
    register unsigned long rdx asm("rdx") = arg3;

    asm volatile(
        "int $0x80"
        : "+a"(rax)
        : "D"(rdi), "S"(rsi), "d"(rdx)
        : "rcx", "r11", "memory"
    );

    return (long)rax;
}
```

## Current syscall table

The table reflects the syscall handler currently present in HYPER's x86-64 kernel. It is an implementation reference, not a promise that the numbers or semantics will never change.

| Number | Operation | Arguments | Return |
| ---: | --- | --- | --- |
| 0 | Exit process | `RDI = exit code` | Does not return normally |
| 1 | Write terminal | `RDI = buffer pointer`, `RSI = byte length` | Bytes written, or negative error |
| 2 | Read keyboard | None | Key value; Ctrl+C aborts the current program |
| 3 | Read A2FS file | `RDI = path`, `RSI = output buffer`, `RDX = capacity` | Bytes read, or negative error |
| 4 | Write A2FS file | `RDI = path`, `RSI = input buffer`, `RDX = byte length` | 0 on success, negative error |
| 5 | Set terminal cursor | `RDI = x`, `RSI = y` | 0 |
| 6 | Clear terminal | None | 0 |
| 7 | Get terminal columns | None | Column count |
| 8 | Get terminal rows | None | Row count |
| 9 | Fill framebuffer rectangle | `RDI=x, RSI=y, RDX=width, RCX=height, R8=0x00RRGGBB` | 0 |
| 10 | Draw bounded text | `RDI=NUL-terminated text, RSI=x, RDX=y, RCX=0x00RRGGBB` | 0, or negative error |
| 11 | Poll PS/2 mouse | None | Packed event: bit 0 present, bits 8-15 buttons, bits 16-31 signed dx, bits 32-47 signed dy |
| 12 | Poll keyboard | None | Key byte, or 0 if no key; Ctrl+C aborts |
| 13 | Get framebuffer width | None | Pixel width |
| 14 | Get framebuffer height | None | Pixel height |
| 15 | List A2FS directory | `RDI=path, RSI=output buffer, RDX=capacity` | Bytes written, or negative error |

Pointers passed by userspace must refer to valid user memory. The kernel performs range checks for the buffer and path arguments used by the current handlers. Syscall 10 copies a bounded NUL-terminated string before drawing it. Syscall 15 writes newline-separated A2FS entry names, with a trailing slash on directory names. The mouse interface is polling-only and currently assumes a three-byte PS/2 mouse packet.

For syscalls 3 and 4, paths are A2FS paths, not host filesystem paths. Filesystem operations require an available, mounted A2FS volume.

## Minimal application structure

The current examples define an explicit `_start` entry point rather than relying on a hosted C++ startup routine:

```cpp
extern "C" [[noreturn]] void _start() {
    static const char message[] = "Hello from HYPER!\n";

    a2syscall(1, (unsigned long)message,
              sizeof(message) - 1, 0);

    a2syscall(0, 0, 0, 0);

    for (;;) {
        asm volatile("pause");
    }
}
```

This is a minimal illustration. Use the actual syscall wrapper and entry conventions from the example sources when building against a particular HYPER revision.

## Build requirements and flags

The Makefiles use GNU Make and a GNU C++ compiler/linker. They compile with freestanding settings such as:

- `-ffreestanding`
- `-fno-exceptions`
- `-fno-rtti`
- `-fno-stack-protector`
- `-fno-pic` and `-fno-pie`
- `-mno-red-zone`
- `-nostdlib` and `-static` at link time

The exact flags differ between examples. Follow each example's Makefile rather than assuming every target uses identical options.

Build the A2EX packer first:

```bash
make -C formats/A2EX
```

Then build a packaged example:

```bash
make -C SDK/examples/editor package
```

The `hello` example's Makefile builds an ELF file; package it explicitly:

```bash
make -C SDK/examples/hello
formats/A2EX/build/a2ex-pack --arch hyper \
  SDK/examples/hello/hello-hyper.elf \
  SDK/examples/hello/hello-hyper.a2ex
```

## Included examples

### `hello/`

A minimal Ring 3 test application. It writes a short message to the terminal and exits.

### `editor/`

A small terminal text editor using keyboard input, cursor positioning, terminal dimensions, and A2FS file read/write syscalls.

Controls documented in its source:

- Arrow keys move the cursor.
- Home and End move to the beginning and end of a line.
- Backspace and Delete remove characters.
- Enter inserts a newline; Tab inserts a tab.
- Ctrl+S saves.
- Ctrl+Q exits. If the document has unsaved changes, Ctrl+Q must be pressed again to discard them.

The editor has a fixed 4096-byte document buffer and a fixed path buffer. It is an example application, not a full-featured editor.

### `a2cc/`

An experimental native HYPER compiler for a restricted C++ subset. The source documents its supported types and constructs. It is not a complete ISO C++ compiler and does not provide the standard library, heap, libc, or an external runtime.
**NOTE**: DO NOT USE A2CC FOR YOUR CODEBASE! IT IS EXPERIMENTAL AND **WILL** CORRUPT NOT ONLY YOUR CODEBASE BUT ITSELF!!!

### `a2cc-workaround/`

Since A2CC corrupts source code for testing purposes this application will create a copy of A2CC-Core.a2ex in your working directory, then copy your source code and then "compiles" it then deletes both the copy of the source
file and the copy of A2CC-Core.a2ex.

## Installing and running an application

The exact image path depends on the HYPER checkout and how its build/run scripts prepare storage. A typical workflow is:

1. Build the application ELF.
2. Package it with `a2ex-pack --arch hyper`.
3. Use the A2FS host utility to place the `.a2ex` file in the HYPER A2FS image.
4. Boot HYPER and mount A2FS.
5. Run the program using the shell's A2EX execution path.

For the A2CC workaround, the example README includes a concrete install sequence. Verify the image path and target directory against your current HYPER build before copying.

## ABI and safety notes

- The syscall interface is early and may change.
- The A2EX loader supports only a limited static ELF subset.
- No general-purpose libc, C++ standard library, dynamic linker, or process isolation guarantees are documented here.
- Treat applications as experimental kernel-adjacent code. A malformed or buggy program may expose kernel defects.
