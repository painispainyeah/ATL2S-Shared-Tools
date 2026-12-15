ATL2S A2CC 0.4.3 WORKAROUND

This is a native HYPER Ring 3 A2EX application.

Files:
  a2cc.cpp          Complete compiler source
  a2cc.ld           ELF linker script
  Makefile          Build/package rules for shared/SDK/examples/a2cc
  a2cc-hyper.a2ex   Packaged HYPER application
  a2cc.a2ex         Same package named for the /src app convention
  build/a2cc-hyper.elf  Linked x86-64 ET_EXEC payload

Workaround safeguards:
  - Separate source, ELF, package, source-verification and package-verification buffers.
  - Rejects identical input and output path strings.
  - CRC32C checks the source before and after compilation/packaging.
  - Reads the generated A2EX back and compares it byte-for-byte.
  - Re-reads the original source after output write and checks its size and CRC.
  - Reports the exact source-file corruption symptom if A2FS changes the input.

Install into the HYPER A2FS image from the ATL2S repository root:

  shared/formats/A2FS/host/build/a2fs-tool mkdir HYPER/build/A2FS.img /src
  shared/formats/A2FS/host/build/a2fs-tool mkdir HYPER/build/A2FS.img /src/a2cc
  shared/formats/A2FS/host/build/a2fs-tool put HYPER/build/A2FS.img shared/SDK/examples/a2cc/a2cc-hyper.a2ex /src/a2cc/a2cc.a2ex

Then boot HYPER, mount A2FS, and run:

  a2fs mount
  a2cc

The compiler is an integer-oriented C++ subset compiler, not a complete ISO C++ implementation.
The verification detects A2FS cross-file corruption; it cannot repair a broken A2FS allocator.
