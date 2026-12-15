# A2CC-SQUARE build driver

This is the SQUARE-targeting build path for the Shared Tools bundle. It invokes the host GNU C++ compiler and linker in freestanding i386 mode, then validates and packages the resulting ELF32 image as A2EX architecture 1.

```sh
make -C formats/A2EX
SDK/examples/SQUARE/a2cc/a2cc-square.sh source.cpp build/source.a2ex
```

The input must define `int main()` and avoid hosted libc, STL, exceptions, RTTI, dynamic allocation, and compiler-generated runtime dependencies. Use the SQUARE syscall ABI (`int $0x80`, EAX number/result, EBX/ECX/EDX arguments) for OS services.

This is deliberately not represented as a port of the old A2CC x86-64 backend. That backend emits REX-prefixed x86-64 instructions and ELF64. A real self-hosted i386 backend requires rewriting the register allocator, instruction emitter, stack/call convention, ELF writer, and syscall stubs. The original source is retained under `SDK/examples/HYPER/a2cc-original/`.
