#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
#
# Build the RP2040 Pico (direct-boot) Blinky demo firmware.
#
# Requirements: an arm-none-eabi GCC toolchain (gcc, objcopy, size) in PATH,
# or set CROSS_COMPILE to a prefix such as arm-none-eabi-. The build produces
# build/firmware.elf (ignored by git) and firmware.hex in this directory.

set -euo pipefail

cd "$(dirname "$0")"

CROSS_COMPILE="${CROSS_COMPILE:-arm-none-eabi-}"
CC="${CROSS_COMPILE}gcc"
OBJCOPY="${CROSS_COMPILE}objcopy"
SIZE="${CROSS_COMPILE}size"

BUILD_DIR="build"
mkdir -p "$BUILD_DIR"

CFLAGS=(
    -mcpu=cortex-m0plus
    -mthumb
    -Os
    -std=c11
    -Wall
    -Wextra
    -ffreestanding
    -fno-builtin
    -fno-tree-loop-distribute-patterns
    -ffunction-sections
    -fdata-sections
)

LDFLAGS=(
    -mcpu=cortex-m0plus
    -mthumb
    -nostdlib
    -T rp2040.ld
    -Wl,--gc-sections
    -Wl,-Map="$BUILD_DIR/firmware.map"
)

"$CC" "${CFLAGS[@]}" -c startup.s -o "$BUILD_DIR/startup.o"
"$CC" "${CFLAGS[@]}" -c main.c -o "$BUILD_DIR/main.o"
"$CC" "${LDFLAGS[@]}" "$BUILD_DIR/startup.o" "$BUILD_DIR/main.o" -o "$BUILD_DIR/firmware.elf"
"$OBJCOPY" -O ihex "$BUILD_DIR/firmware.elf" firmware.hex
"$SIZE" "$BUILD_DIR/firmware.elf"
