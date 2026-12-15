# Documentation

This documentation currently covers **ATL2S HYPER only**. It describes the shared repository's host tools, executable packaging, and Ring 3 examples as they relate to the HYPER x86-64 UEFI system.

## Guides

- [A2EX executable format and tools](A2EX.md)  
  Package layout, validation rules, packer and inspector usage, and current ELF restrictions.
- [A2FS host utility](A2FS-HOST-TOOLS.md)  
  Building `a2fs-tool`, supported commands, image safety, and the relationship to HYPER's kernel filesystem driver.
- [HYPER userspace SDK notes](HYPER-SDK.md)  
  Ring 3 application model, syscall calling convention, build flags, and included examples.
- [Boot contract](BOOT-CONTRACT.md)  
  Prototype boot handoff information relevant to HYPER.

## Source locations

| Component | Source |
| --- | --- |
| A2EX format implementation | `formats/A2EX/` |
| A2FS host-side image utility | `formats/A2FS/host/` |
| HYPER userspace examples | `SDK/examples/` |
| A2FS recovery experiment | `tools/a2fs-unlink-src.cpp` |
| Boot handoff notes | `boot-contract.md` |

## Scope and stability

These documents describe the implementation currently present in this repository and the corresponding HYPER source tree. They are not promises of a frozen ABI. Check the source when developing against a moving revision, and treat format and syscall details as versioned development interfaces until HYPER explicitly stabilizes them.

SQUARE-specific build instructions and usage are intentionally not included yet.
