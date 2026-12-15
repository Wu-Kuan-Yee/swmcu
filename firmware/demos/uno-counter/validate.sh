#!/usr/bin/env bash
# Build and run the end-to-end validation harness for firmware.hex in a
# temporary directory outside the repository.
#
# The harness links only src/sim/cpu_avr.cpp and Qt6::Core.  It finds Qt through
# pkg-config when available, otherwise through CMake (CMAKE_PREFIX_PATH or the
# prefix reported by qtpaths6).
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/../../.." && pwd)"
BUILD_DIR="${TMPDIR:-/tmp}/swmcu-uno-validate-$$"
mkdir -p "$BUILD_DIR"
trap 'rm -rf "$BUILD_DIR"' EXIT

CXX="${CXX:-c++}"

if command -v pkg-config >/dev/null 2>&1 && pkg-config --exists Qt6Core 2>/dev/null; then
    # shellcheck disable=SC2046
    "$CXX" -std=c++20 -O2 -Wall -Wextra -I"$REPO_ROOT/src" \
        $(pkg-config --cflags Qt6Core) \
        "$SCRIPT_DIR/validate_demo.cpp" "$REPO_ROOT/src/sim/cpu_avr.cpp" \
        $(pkg-config --libs Qt6Core) -o "$BUILD_DIR/validate_demo"
else
    QT_PREFIX="${CMAKE_PREFIX_PATH:-}"
    if [ -z "$QT_PREFIX" ] && command -v qtpaths6 >/dev/null 2>&1; then
        QT_PREFIX="$(qtpaths6 --query QT_INSTALL_PREFIX)"
    fi
    cat > "$BUILD_DIR/CMakeLists.txt" <<EOF
cmake_minimum_required(VERSION 3.21)
project(uno_validate LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(Qt6 REQUIRED COMPONENTS Core)
add_executable(validate_demo "${SCRIPT_DIR}/validate_demo.cpp" "${REPO_ROOT}/src/sim/cpu_avr.cpp")
target_include_directories(validate_demo PRIVATE "${REPO_ROOT}/src")
target_link_libraries(validate_demo PRIVATE Qt6::Core)
target_compile_options(validate_demo PRIVATE -O2 -Wall -Wextra)
EOF
    cmake -S "$BUILD_DIR" -B "$BUILD_DIR/build" -DCMAKE_PREFIX_PATH="$QT_PREFIX" >/dev/null
    cmake --build "$BUILD_DIR/build" >/dev/null
    cp "$BUILD_DIR/build/validate_demo" "$BUILD_DIR/validate_demo"
fi

"$BUILD_DIR/validate_demo" "$SCRIPT_DIR/firmware.hex"
