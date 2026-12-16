# A-Shell for ATL2S HYPER

A-Shell is an experimental freestanding Ring 3 desktop application for ATL2S HYPER. Its visual language follows Windows 2000 Professional: teal desktop, classic grey beveled controls, blue active title bars, a Start menu, taskbar, and movable/resizable windows.

## Current features

- Desktop shortcuts and classic Start menu.
- Window focus and z-order, minimize, maximize, close, drag, and resize.
- PS/2 mouse and nonblocking keyboard input.
- Explorer view backed by A2FS directory listing, file open, and directory navigation.
- Notepad with A2FS open/save (`Ctrl+O` / `Ctrl+S`).
- Built-in terminal with `HELP`, `DIR`, `CLS`, `VER`, and `EXIT`.
- Control Panel and About windows.
- Keyboard shortcuts: Esc closes the active window, Tab cycles windows, and Ctrl+Q closes Notepad.

## Build

From the ATL2S-Shared-Tools repository root:

```sh
make -C formats/A2EX
make -C SDK/apps/ashell PLATFORM=hyper package
```

This produces `SDK/apps/ashell/build/hyper/ashell-hyper.a2ex`. Import it into the HYPER A2FS image:

```sh
formats/A2FS/host/build/a2fs-tool mkdir HYPER/build/A2FS.img /src
formats/A2FS/host/build/a2fs-tool mkdir HYPER/build/A2FS.img /src/ashell
formats/A2FS/host/build/a2fs-tool put HYPER/build/A2FS.img \
  SDK/apps/ashell/build/hyper/ashell-hyper.a2ex /src/ashell/ashell.a2ex
```

Then boot HYPER, mount A2FS, and run `ashell` from the kernel shell's generic application resolver.

## Kernel ABI additions

This app requires the HYPER `ashell/windows2000-shell` kernel branch. It adds syscalls 9-15 for rectangle drawing, text drawing, mouse polling, nonblocking keyboard polling, framebuffer dimensions, and A2FS directory listing. The mouse driver is polling-only and does not install an IRQ handler.

## Limitations

This is the first HYPER target. The shared desktop UI is separated from its register-level syscall adapter: `platform_hyper.cpp` is active, while `platform_square.cpp` defines the i386 adapter for the planned SQUARE port. SQUARE still needs VBE graphics handoff and matching kernel syscalls 9-15 before it can run the graphical desktop. The SQUARE target is therefore an ABI scaffold, not a supported runnable build yet. The current HYPER userspace model still runs one A2EX image at a time; the windows are managed inside A-Shell, not separate processes. Font rendering currently uses the kernel's compact built-in bitmap glyph set.
