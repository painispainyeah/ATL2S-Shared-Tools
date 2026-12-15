#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../../../.." && pwd)"
CXX="${CXX:-g++}"
LD="${LD:-ld}"
PACKER="${PACKER:-$ROOT/formats/A2EX/build/a2ex-pack}"
usage(){ echo "Usage: $0 input.cpp output.a2ex"; }
if [[ $# -ne 2 ]]; then usage; exit 2; fi
SRC="$1"; OUT="$2"; [[ -f "$SRC" ]] || { echo "A2CC-SQUARE: source not found: $SRC" >&2; exit 1; }
command -v "$CXX" >/dev/null || { echo "A2CC-SQUARE: g++ not found" >&2; exit 1; }
command -v "$LD" >/dev/null || { echo "A2CC-SQUARE: ld not found" >&2; exit 1; }
[[ -x "$PACKER" ]] || { echo "Build A2EX first: make -C '$ROOT/formats/A2EX'" >&2; exit 1; }
TMP="$(mktemp -d)"; trap 'rm -rf "$TMP"' EXIT
cat > "$TMP/start.cpp" <<'START'
#include <stdint.h>
extern "C" int main();
extern "C" [[noreturn]] void _start(){int rc=main();register uint32_t eax asm("eax")=0;register uint32_t ebx asm("ebx")=(uint32_t)rc;asm volatile("int $0x80":"+a"(eax):"b"(ebx):"memory","cc");for(;;)asm volatile("hlt");}
START
FLAGS=(-m32 -march=i386 -std=c++17 -O2 -Wall -Wextra -ffreestanding -fno-exceptions -fno-rtti -fno-stack-protector -fno-pic -fno-pie -fno-builtin -fno-unwind-tables -fno-asynchronous-unwind-tables)
"$CXX" "${FLAGS[@]}" -c "$SRC" -o "$TMP/user.o"
"$CXX" "${FLAGS[@]}" -c "$TMP/start.cpp" -o "$TMP/start.o"
cat > "$TMP/link.ld" <<'LINK'
ENTRY(_start)
PHDRS { text PT_LOAD FLAGS(5); data PT_LOAD FLAGS(6); }
SECTIONS { . = 0x40000000; .text : ALIGN(16) { *(.text .text.*) *(.rodata .rodata.*) } :text . = ALIGN(0x1000); .data : ALIGN(16) { *(.data .data.*) } :data .bss : ALIGN(16) { *(COMMON) *(.bss .bss.*) } :data /DISCARD/ : { *(.comment) *(.note .note.*) *(.eh_frame .eh_frame.*) *(.gcc_except_table .gcc_except_table.*) } }
LINK
"$LD" -m elf_i386 -nostdlib -static -T "$TMP/link.ld" --build-id=none -o "$TMP/program.elf" "$TMP/start.o" "$TMP/user.o"
"$PACKER" --arch square "$TMP/program.elf" "$OUT"
echo "A2CC-SQUARE: created $OUT"
