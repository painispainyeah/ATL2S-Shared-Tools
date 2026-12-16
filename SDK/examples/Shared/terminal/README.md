# ATL2S HYPER Terminal

The built-in A-Shell Terminal is a graphical Ring 3 application. It is pinned to the top of the Start menu and owns a terminal I/O session for CLI applications launched from its prompt.

CLI programs keep using the normal HYPER ABI:
- syscall 1 writes to the owning Terminal instead of the kernel text console.
- syscall 2 reads from the Terminal's input queue (non-blocking for terminal-attached processes; zero means no character is available).
- CLI applications launched by a Terminal inherit that Terminal's input/output session.
- Graphical applications continue using the drawing syscalls.

The Terminal supports the native HYPER shell commands, including `help`, `ls`, `cd`, `read`, `write`, `ps`, `kill`, and application launch by name. Use `exit` or `quit` to close it.

## Build

From the ATL2S-Shared-Tools repository root:

```sh
make -C formats/A2EX
make -C SDK/examples/Shared/terminal PLATFORM=hyper package
```

The packaged application is written to:

```text
SDK/examples/Shared/terminal/build/hyper/terminal.a2ex
```

Install it in the A2FS image at:

```text
/src/terminal/terminal.a2ex
```

A-Shell pins `Terminal` in Start regardless of the contents of `/src`, but the A2EX package must be present at that system path for it to launch. Other applications remain dynamically discovered from `/src/NAME/NAME.a2ex`.
