#!/usr/bin/env bash
# Build firmware/demos/uno-counter/firmware.hex from main.S using the bundled
# Python assembler (no AVR toolchain required).  Re-running is deterministic:
# the generated Intel HEX is byte-for-byte identical.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/../../.." && pwd)"
PYTHON="${PYTHON:-python3}"

"$PYTHON" "$REPO_ROOT/tools/avr_asm.py" "$SCRIPT_DIR/main.S" -o "$SCRIPT_DIR/firmware.hex"
