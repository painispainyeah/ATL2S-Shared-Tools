# ATL2S HYPER Terminal

A standalone Ring 3 command-line application for HYPER. It runs in the kernel text console and uses the existing A2EX syscall ABI.

## Commands

- `HELP` - show commands
- `VER` - show version
- `CLS` - clear the console
- `LS [PATH]` - list an A2FS directory
- `CAT PATH` - print a file
- `WRITE PATH TEXT` - create or overwrite a file
- `EXIT` / `QUIT` - return to the kernel shell

## Build

From the ATL2S-Shared-Tools repository root:

```sh
make -C formats/A2EX
make -C SDK/apps/terminal package
```

Copy `SDK/apps/terminal/build/hyper/terminal.a2ex` into the A2FS image at:

```text
/src/terminal/terminal.a2ex
```

The HYPER kernel shell's generic application resolver then launches it with:

```text
terminal
```
