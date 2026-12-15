# ATL2S SQUARE Ring 3 SDK

SQUARE is i386. The syscall gate is `int $0x80`, with:
- `EAX`: syscall number / result
- `EBX`, `ECX`, `EDX`: arguments

| Number | Operation | Arguments |
|---:|---|---|
| 0 | Exit | `EBX=exit code` |
| 1 | Write | `EBX=buffer`, `ECX=length` |
| 2 | Read key | none |
| 3 | Read A2FS file | `EBX=path`, `ECX=buffer`, `EDX=capacity` |
| 4 | Write A2FS file | `EBX=path`, `ECX=buffer`, `EDX=length` |
| 5 | Clear console | none |

User pointers must be within the SQUARE user mapping (`0x40000000` onward). The current loader validates static ELF32/i386 ET_EXEC segments and enters the executable at its ELF entry point.

## Build

From the bundle root:

```sh
make all
```

This builds and packages the hello and editor examples as A2EX architecture 1 (`i386`).

Build an application using the A2CC-SQUARE compatibility driver:

```sh
make tools
SDK/examples/SQUARE/a2cc/a2cc-square.sh app.cpp build/app.a2ex
```

The driver is host-side and invokes GNU `g++`/`ld` with freestanding i386 flags. Application code must not use hosted libc/C++ runtime features and must call SQUARE syscalls directly where OS services are needed. It is not the old A2CC's self-hosted compiler backend.

## Editor controls

- Type printable characters.
- Enter inserts a newline; Tab inserts a tab.
- Backspace/Delete remove characters.
- Arrow keys move the cursor; Home/End move to line boundaries.
- Ctrl+S saves; Ctrl+Q exits. A second Ctrl+Q confirms discarding unsaved changes.

The editor redraws the document after each key because SQUARE currently exposes no cursor-position or terminal-size syscall. Its document limit is 4095 bytes.
