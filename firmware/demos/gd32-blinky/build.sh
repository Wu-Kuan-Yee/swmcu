#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
#
# Build the GD32VF103 blinky demo into firmware.hex.
#
# Requirements:
#   * A RISC-V bare-metal GCC toolchain in PATH (default prefix riscv64-elf-,
#     override with CROSS_COMPILE=/path/to/riscv32-unknown-elf-).
#   * The rv32i/ilp32 multilib, which ships with the standard RISC-V GCC.
#
# Usage:
#   ./build.sh
#
# Outputs:
#   firmware.hex       Intel HEX image at 0x08000000 (tracked, loaded by the app)
#   build/firmware.elf ELF with symbols (ignored by version control)
#   build/firmware.dis Disassembly used to check the instruction set
#   build/firmware.map Linker map

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT_DIR"

CROSS_COMPILE="${CROSS_COMPILE:-riscv64-elf-}"
CC="${CROSS_COMPILE}gcc"
OBJCOPY="${CROSS_COMPILE}objcopy"
OBJDUMP="${CROSS_COMPILE}objdump"
NM="${CROSS_COMPILE}nm"
SIZE="${CROSS_COMPILE}size"

for tool in "$CC" "$OBJCOPY" "$OBJDUMP" "$NM" "$SIZE"; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "error: required tool '$tool' not found in PATH" >&2
        echo "hint: install a RISC-V bare-metal GCC toolchain or set CROSS_COMPILE" >&2
        exit 1
    fi
done

MARCH="rv32i_zicsr"
MABI="ilp32"

# -mno-relax keeps the generated code straightforward (no linker relaxation),
# -msmall-data-limit=0 avoids GP-relative accesses, and -fno-builtin plus
# -ffreestanding keeps libc out of the image.
CFLAGS=(
    -march="$MARCH"
    -mabi="$MABI"
    -O2
    -g
    -Wall
    -Wextra
    -Werror
    -ffreestanding
    -fno-builtin
    -fno-common
    -fno-stack-protector
    -fno-asynchronous-unwind-tables
    -fno-unwind-tables
    -msmall-data-limit=0
    -mno-relax
)
ASFLAGS=(
    -march="$MARCH"
    -mabi="$MABI"
    -g
    -mno-relax
)
LDFLAGS=(
    -march="$MARCH"
    -mabi="$MABI"
    -nostdlib
    -nostartfiles
    -T linker.ld
    -Wl,--no-relax
    -Wl,--build-id=none
    -Wl,-Map="$SCRIPT_DIR/build/firmware.map"
)

BUILD_DIR="$SCRIPT_DIR/build"
mkdir -p "$BUILD_DIR"

echo "==> Compiling crt0.S"
"$CC" "${ASFLAGS[@]}" -c crt0.S -o "$BUILD_DIR/crt0.o"

echo "==> Compiling main.c"
"$CC" "${CFLAGS[@]}" -c main.c -o "$BUILD_DIR/main.o"

echo "==> Linking firmware.elf"
"$CC" "${LDFLAGS[@]}" "$BUILD_DIR/crt0.o" "$BUILD_DIR/main.o" -o "$BUILD_DIR/firmware.elf"

echo "==> Writing firmware.hex"
# binutils writes CRLF line endings for Intel HEX on some hosts; normalise to
# LF so the tracked image is identical on every platform.
"$OBJCOPY" -O ihex "$BUILD_DIR/firmware.elf" "$BUILD_DIR/firmware.raw.hex"
tr -d '\r' < "$BUILD_DIR/firmware.raw.hex" > "$BUILD_DIR/firmware.hex"
rm -f "$BUILD_DIR/firmware.raw.hex"
cp "$BUILD_DIR/firmware.hex" "$SCRIPT_DIR/firmware.hex"

echo "==> Generating disassembly"
"$OBJDUMP" -d -M no-aliases "$BUILD_DIR/firmware.elf" > "$BUILD_DIR/firmware.dis"

if [ -n "$("$NM" -u "$BUILD_DIR/firmware.elf")" ]; then
    echo "error: firmware has unresolved symbols:" >&2
    "$NM" -u "$BUILD_DIR/firmware.elf" >&2
    exit 1
fi

echo "==> Image size"
"$SIZE" "$BUILD_DIR/firmware.elf"
echo "==> Done: $SCRIPT_DIR/firmware.hex"
