# A-Shell for ATL2S HYPER

A-Shell is an experimental freestanding Ring 3 desktop application for ATL2S HYPER. Its visual language follows Windows 2000 Professional: teal desktop, classic grey beveled controls, blue active title bars, a Start menu, taskbar, and movable/resizable windows.

## Current features

- Desktop shortcuts and classic Start menu.
- Window focus and z-order, minimize, maximize, close, drag, and resize.
- PS/2 mouse and nonblocking keyboard input.
- Adjustable pointer sensitivity (50%-500%) with a draggable slider, pointer acceleration, vertical-axis inversion, left/right button swapping, and a large-cursor option.
- A desktop Terminal shortcut opens the built-in terminal window directly.
- Settings are persisted in `/A-SHELL.CFG` on A2FS.
- Explorer view backed by A2FS directory listing, file open, and directory navigation.
- Notepad with A2FS open/save (`Ctrl+O` / `Ctrl+S`).
- Built-in desktop terminal window bridged to the native ATL2S HYPER shell through syscall 17. Native shell commands such as `help`, `ls`, `pwd`, `cd`, `mkdir`, `read`, `write`, `cpy`, `a2fs`, `halt`, and `reboot` execute through the kernel shell parser; `CLS`/`CLEAR` clear the terminal and `EXIT` closes its window. Multiline command output is displayed with scrolling.
- Control Panel and About windows.
- Keyboard shortcuts: Esc closes the active window, Tab cycles windows, and Ctrl+Q closes Notepad.

## Build

From the ATL2S-Shared-Tools repository root:

```sh
make -C formats/A2EX
make -C SDK/apps/ashell PLATFORM=hyper package
```

This produces `SDK/apps/ashell/build/hyper/ashell-hyper.a2ex`. Import it into the HYPER A2FS image, for example:

```sh
a2fs-tool put HYPER/build/A2FS.img \
  SDK/apps/ashell/build/hyper/ashell-hyper.a2ex /src/ashell/ashell.a2ex
```

Then boot HYPER, mount A2FS, and run `ashell` from the kernel shell's generic application resolver.

## Standalone terminal

A separate text-mode terminal application is available in `SDK/apps/terminal`. Build it with:

```sh
make -C SDK/apps/terminal package
```

Place the resulting `terminal.a2ex` at `/src/terminal/terminal.a2ex` in A2FS, then launch it from the HYPER kernel shell with:

```text
terminal
```

The standalone terminal supports `HELP`, `VER`, `CLS`, `LS`, `CAT`, `WRITE`, and `EXIT`.

## Kernel ABI

A-Shell uses HYPER syscalls 9-15 for rectangle drawing, text drawing, mouse polling, nonblocking keyboard polling, framebuffer dimensions, and A2FS directory listing. The PS/2 mouse driver is polling-only and does not install an IRQ handler. It now accumulates movement from every packet drained during a poll (rather than dropping all but the last packet), drains a larger pending queue, and requests a 200 Hz reporting rate where supported.

## Limitations

This is the HYPER target. The shared desktop UI is separated from its register-level syscall adapter: `platform_hyper.cpp` is active, while `platform_square.cpp` defines the i386 adapter for the planned SQUARE port. SQUARE still needs VBE graphics handoff and matching kernel syscalls 9-15 before it can run the graphical desktop. The SQUARE target is therefore an ABI scaffold, not a supported runnable build yet.

The current HYPER userspace model still runs one A2EX image at a time; the desktop windows are managed inside A-Shell, not separate processes. The standalone terminal is another A2EX app and therefore replaces the current foreground app rather than opening as a child process. Font rendering currently uses the kernel's compact built-in bitmap glyph set.


## Run on Windows without ATL2S

A native Windows host backend is included in this directory. It runs the same shared ashell.cpp source without booting HYPER or starting QEMU.

Requirements: Windows 10/11, Python 3 with Tkinter, and the MSYS2 UCRT64 MinGW-w64 compiler (g++) on PATH.

Open open_runner_tool.bat for the Run / Stop / Restart / Build Only control panel. The runner compiles ashell.cpp with platform_win32.cpp and opens the actual desktop in a native Windows window. See WINDOWS_RUNNER.md for setup, syscall coverage, and host filesystem behavior.

The runner's virtual A2FS volume is stored in runner-data beside the executable. The desktop Terminal executes commands through the current user's Windows cmd.exe.
