# ATL2S Shared Tools Wiki

This repository contains host-side tools, executable-format utilities, and userspace examples maintained alongside the ATL2S operating-system family.

> **Current documentation scope: HYPER only.** SQUARE-specific workflows are intentionally not documented or claimed as supported here.

## Start here

- [A2EX format and tools](A2EX.md)
- [A2FS host utility](A2FS-Host-Tools.md)
- [HYPER userspace SDK](HYPER-SDK.md)
- [Recovery experiments and A2CC](Experiments.md)

## Repository map

| Path | Purpose |
|---|---|
| `formats/A2EX/` | A2EX definitions, validation, packer, inspector |
| `formats/A2FS/host/` | Offline A2FS image utility |
| `SDK/examples/` | HYPER Ring 3 examples and experiments |
| `tools/a2fs-unlink-src.cpp` | Narrow image-specific recovery experiment |
| `documentation/` | Existing format, SDK, and host-tool guides |

## Relationship to the OS repositories

- [ATL2S HYPER](https://github.com/painispainyeah/ATL2S-HYPER): x86-64 UEFI system and current documented target.
- [ATL2S SQUARE](https://github.com/painispainyeah/ATL2S-SQUARE): 32-bit BIOS edition; not currently covered by this repository's documented SDK workflow.

The host tools are separate from kernel drivers. A2FS host utilities edit image files offline; HYPER's kernel driver accesses a mounted volume at runtime.

## Workspace layout

The A2FS host utility expects a sibling HYPER checkout named `HYPER`:

```text
workspace/
├── HYPER/
└── ATL2S-Shared-Tools/
```

Clone both repositories into that layout before building the A2FS host utility.

## Stability

These tools and interfaces are experimental. A2EX, A2FS, the HYPER syscall ABI, and example build assumptions may change. Treat generated packages and disk images as development artifacts.
