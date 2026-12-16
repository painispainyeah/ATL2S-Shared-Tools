# A-Shell Windows Runner

The Windows Runner executes the same ashell.cpp used by the ATL2S targets. It supplies a Win32 implementation of the A-Shell platform syscall interface. It is not a second desktop implementation or a visual mock-up.

## Requirements

- Windows 10 or 11.
- MSYS2 MinGW-w64 UCRT64 toolchain, with g++ available on PATH.
- Install MSYS2 from https://www.msys2.org/
- In the MSYS2 UCRT64 terminal run: pacman -S --needed mingw-w64-ucrt-x86_64-gcc
- Add C:\msys64\ucrt64\bin to the Windows PATH.

## Run

Double-click run_windows.bat in this directory.

The script compiles ashell.cpp together with platform_win32.cpp, then starts ashell-windows.exe. The desktop opens in a resizable native Windows window. A separate console displays runner diagnostics.

## Host compatibility

| A-Shell call | Windows implementation |
|---|---|
| 0 | Exit runner |
| 3 | Read file from virtual A2FS root |
| 4 | Write file to virtual A2FS root |
| 9 | Draw filled rectangle into framebuffer |
| 10 | Draw text into framebuffer |
| 11 | Poll mouse movement and button state |
| 12 | Poll keyboard input |
| 13 / 14 | Current framebuffer width / height |
| 15 | List a virtual A2FS directory |
| 16 | Present the completed framebuffer |
| 17 | Execute terminal commands through Windows host shell |

The virtual A2FS root is runner-data beside the executable. A-Shell paths such as /NOTES.TXT and /A-SHELL.CFG map into that folder. Path traversal outside the virtual root is rejected.

The desktop Terminal runs commands through cmd.exe as the current Windows user. This is a real host terminal, not a fake output generator. Commands therefore have the same permissions as the user running the app.

## Notes

- The runner starts at 1024x768 and follows the native window client size.
- Mouse, keyboard, framebuffer drawing, A2FS-style files and terminal bridging are implemented.
- This is a development/test host. It does not emulate ATL2S kernel internals, boot, scheduling, or hardware drivers.
- A-Shell remains the single source of desktop behavior. Changes to ashell.cpp are picked up the next time the runner is built.


## Runner control panel

Double-click open_runner_tool.bat to open the GUI controller. It provides:

- Run: build the current shared desktop source and launch it.
- Stop: close the Windows desktop process.
- Restart: rebuild and relaunch.
- Build only: check compilation without starting the desktop.
- A live output panel for compiler diagnostics and runtime messages.

The editor can launch runner_tool.py from this same directory to expose the same Run, Stop and Restart workflow alongside its design controls.
