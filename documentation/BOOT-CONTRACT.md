# ATL2S boot contract

The root-level `boot-contract.md` records the current prototype handoff shared by ATL2S bootloaders and kernels. This page highlights the HYPER side of that contract.

## HYPER entry conditions

- Platform: x86-64 PC.
- Boot environment: UEFI.
- Kernel image: `\\ATL2S\\HYPER.KRN` on the EFI System Partition.
- Kernel format: little-endian ELF64 for `EM_X86_64`.
- Entry point: the ELF64 `e_entry` value.
- CPU mode: x86-64 long mode is active.
- UEFI boot services have been exited before kernel entry.
- `RDI` points to the `A2BootInfo` handoff structure.

## Shared identifiers

| Field | Value | Meaning |
| --- | ---: | --- |
| Signature | `0x54423241` | `A2BT` |
| Version | 1 | Prototype contract version |
| Platform | 2 | HYPER |
| Boot mode | 2 | UEFI |

The Classic/SQUARE values are included in the root contract for cross-edition context only. This repository's current tool documentation targets HYPER.

## Stability

This is a working prototype contract, not a frozen ABI. Structure fields and loader behavior must be checked against the matching HYPER source revision before relying on them.
