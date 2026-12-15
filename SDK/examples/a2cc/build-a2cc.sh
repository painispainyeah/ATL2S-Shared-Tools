#!/usr/bin/env bash
# Build the ATL2S A2CC HYPER executable and optionally package it as A2EX.
# Place this file in ATL2S-Shared-Tools/SDK/examples/a2cc/.

set -Eeuo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
TOOLS_ROOT="$(cd -- "$SCRIPT_DIR/../../.." && pwd)"
BUILD_DIR="$SCRIPT_DIR/build"
OUTPUT_DIR="$SCRIPT_DIR"
SOURCE=""
CXX="${CXX:-x86_64-linux-gnu-g++}"
LD="${LD:-x86_64-linux-gnu-ld}"
PACKER="$TOOLS_ROOT/formats/A2EX/build/a2ex-pack"
MAKE_PACKAGE=1
VERBOSE=0

usage() {
    cat <<'USAGE'
A2CC HYPER build utility

Usage:
  ./build-a2cc.sh [options]

Options:
  -s, --source FILE       A2CC C++ source file
  -o, --output-dir DIR    Output directory (default: this directory)
      --cxx PATH          Cross C++ compiler (default: x86_64-linux-gnu-g++)
      --ld PATH           Cross linker (default: x86_64-linux-gnu-ld)
      --packer PATH       A2EX packer executable
      --elf-only          Build ELF only; skip A2EX packaging
  -c, --clean             Remove this utility's build directory and outputs
  -v, --verbose           Print commands while building
  -h, --help              Show this help

Default source selection:
  a2cc.cpp, then a2cc(5).cpp

Outputs:
  a2cc-hyper.elf
  a2cc-hyper.a2ex (unless --elf-only is used)
USAGE
}

log() { printf '[A2CC] %s\n' "$*"; }
die() { printf '[A2CC] ERROR: %s\n' "$*" >&2; exit 1; }
run() {
    if (( VERBOSE )); then
        printf '+'
        printf ' %q' "$@"
        printf '\n'
    fi
    "$@"
}

while (($#)); do
    case "$1" in
        -s|--source) (($# >= 2)) || die "Missing value for $1"; SOURCE="$2"; shift 2 ;;
        -o|--output-dir) (($# >= 2)) || die "Missing value for $1"; OUTPUT_DIR="$2"; shift 2 ;;
        --cxx) (($# >= 2)) || die "Missing value for $1"; CXX="$2"; shift 2 ;;
        --ld) (($# >= 2)) || die "Missing value for $1"; LD="$2"; shift 2 ;;
        --packer) (($# >= 2)) || die "Missing value for $1"; PACKER="$2"; shift 2 ;;
        --elf-only) MAKE_PACKAGE=0; shift ;;
        -c|--clean) rm -rf -- "$BUILD_DIR"; rm -f -- "$OUTPUT_DIR/a2cc-hyper.elf" "$OUTPUT_DIR/a2cc-hyper.a2ex"; log "Cleaned build outputs."; exit 0 ;;
        -v|--verbose) VERBOSE=1; shift ;;
        -h|--help) usage; exit 0 ;;
        *) die "Unknown option: $1 (use --help)" ;;
    esac
done

if [[ -z "$SOURCE" ]]; then
    if [[ -f "$SCRIPT_DIR/a2cc.cpp" ]]; then
        SOURCE="$SCRIPT_DIR/a2cc.cpp"
    elif [[ -f "$SCRIPT_DIR/a2cc(5).cpp" ]]; then
        SOURCE="$SCRIPT_DIR/a2cc(5).cpp"
    else
        die "No source found. Pass --source FILE or place a2cc.cpp in $SCRIPT_DIR"
    fi
fi

[[ -f "$SOURCE" ]] || die "Source file not found: $SOURCE"
SOURCE="$(cd -- "$(dirname -- "$SOURCE")" && pwd)/$(basename -- "$SOURCE")"

command -v "$CXX" >/dev/null 2>&1 || die "C++ compiler not found: $CXX"
command -v "$LD" >/dev/null 2>&1 || die "Linker not found: $LD"

if (( MAKE_PACKAGE )); then
    [[ -x "$PACKER" ]] || die "A2EX packer not found or not executable: $PACKER\nBuild it with: make -C '$TOOLS_ROOT/formats/A2EX'"
fi

mkdir -p -- "$BUILD_DIR" "$OUTPUT_DIR"
OBJECT="$BUILD_DIR/a2cc.o"
ELF="$OUTPUT_DIR/a2cc-hyper.elf"
A2EX="$OUTPUT_DIR/a2cc-hyper.a2ex"
LINKER_SCRIPT="$SCRIPT_DIR/a2cc.ld"
GENERATED_LD=0

if [[ ! -f "$LINKER_SCRIPT" ]]; then
    LINKER_SCRIPT="$BUILD_DIR/a2cc-generated.ld"
    GENERATED_LD=1
    cat > "$LINKER_SCRIPT" <<'LINKER'
ENTRY(_start)
PHDRS { text PT_LOAD FLAGS(5); data PT_LOAD FLAGS(6); }
SECTIONS {
  . = 0x40000000;
  .text : ALIGN(16) { *(.text .text.*) *(.rodata .rodata.*) } :text
  . = ALIGN(0x1000);
  .data : { *(.data .data.*) } :data
  .bss : { *(COMMON) *(.bss .bss.*) } :data
  /DISCARD/ : { *(.comment) *(.note .note.*) *(.eh_frame .eh_frame.*) *(.gcc_except_table .gcc_except_table.*) }
}
LINKER
fi

CXXFLAGS=(
    -std=c++17 -O2 -Wall -Wextra
    -ffreestanding -fno-exceptions -fno-rtti
    -fno-stack-protector -fno-pic -fno-pie -fno-builtin
    -fno-unwind-tables -fno-asynchronous-unwind-tables
    -fno-use-cxa-atexit -mno-red-zone -mno-mmx -mno-sse
    -mno-sse2 -mcmodel=small
)

log "Source: $SOURCE"
log "Compiling freestanding x86-64 object..."
run "$CXX" "${CXXFLAGS[@]}" -c "$SOURCE" -o "$OBJECT"

log "Linking HYPER ELF64 executable..."
run "$LD" -nostdlib -static -T "$LINKER_SCRIPT" -z max-page-size=0x1000 --build-id=none -o "$ELF" "$OBJECT"

command -v readelf >/dev/null 2>&1 || die "readelf is required for ELF validation"
readelf -h "$ELF" | grep -q 'ELF64' || die "Output is not ELF64"
readelf -h "$ELF" | grep -q 'EXEC' || die "Output is not an executable ELF"

ELF_BYTES="$(wc -c < "$ELF" | tr -d ' ')"
log "ELF created: $ELF ($ELF_BYTES bytes)"

# The current HYPER shell loader has a 4 KiB user image buffer. Report this
# separately from successful compilation/package generation; do not silently
# pretend a large compiler image can be launched by that loader.
MAX_LOAD=0
while IFS= read -r segment_size; do
    segment_size="${segment_size#0x}"
    [[ "$segment_size" =~ ^[0-9a-fA-F]+$ ]] || continue
    segment_bytes=$((16#$segment_size))
    (( segment_bytes > MAX_LOAD )) && MAX_LOAD=$segment_bytes
done < <(readelf -lW "$ELF" | awk '$1 == "LOAD" { print $6 }')
if (( MAX_LOAD > 4096 )); then
    log "WARNING: largest PT_LOAD memory segment is $MAX_LOAD bytes."
    log "The currently documented HYPER shell loader only has a 4096-byte user image buffer."
    log "This package may build correctly but will not load until that loader limit is addressed."
fi

if (( MAKE_PACKAGE )); then
    log "Packaging A2EX for HYPER..."
    run "$PACKER" --arch hyper "$ELF" "$A2EX"
    [[ -s "$A2EX" ]] || die "A2EX packer did not produce an output file"
    log "A2EX created: $A2EX ($(wc -c < "$A2EX" | tr -d ' ') bytes)"
fi

log "Build completed successfully."
if (( ! MAKE_PACKAGE )); then
    log "ELF only mode: no A2EX package was generated."
fi
