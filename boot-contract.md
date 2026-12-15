# ATL2S boot contract v0.1 (prototype)

Both loaders pass a pointer to an A2BootInfo structure in the first argument
register: EBX for Classic (32-bit) and RDI for HYPER (x86-64 UEFI ABI).

The initial structure is intentionally small and will be revised together
with the kernel design.

## Classic
- Entry: physical address 0x00010000, 32-bit protected mode.
- EAX = 0x54423241 (`A2BT`).
- EBX points to the 32-bit Classic boot information block.
- Flat kernel binary linked at 0x10000.
- BIOS disk geometry is used; kernel begins at LBA 9.

## HYPER
- Entry: ELF64 `e_entry`, long mode already active, UEFI boot services exited.
- RDI points to A2BootInfo.
- Kernel file: `\ATL2S\HYPER.KRN` on the EFI System Partition.
- ELF machine must be x86-64 (EM_X86_64), little-endian ELF64.

## Shared semantic fields
- signature: 0x54423241 (`A2BT`)
- version: 1
- platform: 1 = SQUARE Classic, 2 = HYPER
- boot_mode: 0 = BIOS, 2 = UEFI

This is a working prototype contract, not yet a frozen ABI. In particular,
the Classic loader's memory-map and framebuffer fields are not populated yet.
