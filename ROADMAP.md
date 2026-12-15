# ATL2S Shared Tools Roadmap

This roadmap covers the shared host-side tools, format utilities, and SDK examples in this repository.

**Current target: ATL2S HYPER only.** SQUARE support is explicitly outside the scope of this roadmap for now. A tool supporting a shared data format does not, by itself, establish support for the SQUARE operating-system edition.

This document tracks intended development work. A planned feature is not automatically a bug in the current code.

## Status legend

- [x] Implemented: present in the repository's current documented implementation.
- [ ] Planned: intended work that is not yet complete.
- [ ] In progress: use this only when implementation has actually started.
- **Validation needed:** implementation exists, but its behaviour still needs broader or repeatable testing.

## 1. A2EX tools

- [x] A2EX packer.
- [x] A2EX inspector.
- [x] Shared format validation code.
- [x] HYPER x86-64 packaging path.
- [ ] Build a shared set of valid and invalid A2EX test fixtures.
- [ ] Test header fields, payload lengths, checksums, architecture identifiers, and malformed inputs.
- [ ] Cross-check packer and inspector output against the HYPER kernel loader.
- [ ] Improve diagnostics for unsupported ELF types, architectures, and payloads.
- [ ] Document compatibility/versioning rules as the format evolves.

## 2. A2FS host tools

- [x] Host-side A2FS image utility.
- [x] Directory listing and directory creation operations.
- [x] File import, extraction, and removal workflows.
- [ ] Add automated tests for normal and malformed filesystem images.
- [ ] Improve validation before mutating filesystem images.
- [ ] Improve error reporting and handling of interrupted operations.
- [ ] Test interoperability with A2FS images created and mounted by HYPER.
- [ ] Add safe inspection and verification options that do not modify the image.
- [ ] Document backup and recovery procedures.

Mutating commands should always be tested on disposable copies of disk images. The host utility is not a substitute for a complete in-kernel filesystem implementation.

## 3. HYPER SDK and examples

- [x] Initial HYPER Ring 3 examples.
- [x] Example build flow for supported static ELF64 executables.
- [x] Documentation of the current syscall interface.
- [ ] Expand examples as the HYPER userspace ABI stabilizes.
- [ ] Add reusable startup/runtime support where appropriate.
- [ ] Add examples for file I/O, arguments, memory allocation, and process termination as the kernel supports them.
- [ ] Add SDK headers and clear version/compatibility checks.
- [ ] Provide a small collection of native HYPER utilities.

SDK examples must not assume syscalls or runtime facilities that the current HYPER kernel does not provide.

## 4. A2CC and compiler experiments

- [x] Existing experimental A2CC-related material is retained as experimental work.
- [ ] Decide whether A2CC remains an archive/experiment or receives a separately scoped development plan.
- [ ] Do not make A2CC a required part of the HYPER build until it can reliably produce executables accepted by the current toolchain and kernel.

A2CC is not currently treated as a production compiler or a prerequisite for ATL2S.

## 5. Recovery and maintenance utilities

- [x] Existing narrowly targeted A2FS unlink/recovery experiment.
- [ ] Clearly document the exact image/layout assumptions of the recovery utility.
- [ ] Add safeguards against operating on unexpected images.
- [ ] Create disposable test images covering the specific recovery scenario.
- [ ] Keep recovery tooling separate from normal filesystem operations until it is broadly validated.

The existing recovery program is not a general-purpose A2FS repair tool.

## 6. Documentation and developer workflow

- [x] Repository README and documentation index.
- [x] A2EX format and utility notes.
- [x] A2FS host-tool guide.
- [x] HYPER SDK notes.
- [x] Boot-contract notes.
- [ ] Keep command examples synchronized with actual tool help output.
- [ ] Document supported compiler/toolchain versions.
- [ ] Add troubleshooting notes for common build and image errors.
- [ ] Document compatibility expectations between tool versions and HYPER revisions.

## Scope and compatibility

- This repository currently documents and targets HYPER only.
- SQUARE-specific tooling and SDK support are not included in this roadmap.
- A2EX and A2FS are ATL2S format-family components, but implementation and integration status must be checked separately for each operating-system edition.
