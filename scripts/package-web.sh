#!/usr/bin/env bash
# Build and package swmcu for the web (Qt 6.8+ for WebAssembly).
#
# Output:
#   dist/swmcu-web/                  deployable static site (index.html, swmcu.js,
#                                    swmcu.wasm, qtloader.js, serve.py, ...)
#   dist/swmcu-<version>-web.zip     zip archive of dist/swmcu-web/ (best effort)
#
# Environment:
#   QT_WASM_PATH           Qt for WebAssembly kit prefix (fallback: QT_ROOT_DIR)
#   QT_HOST_PATH           Optional host Qt prefix for kits that need it
#   EMSDK                  Emscripten SDK root; the script sources $EMSDK/emsdk_env.sh
#                          when em++ is not already on PATH
#   SWMCU_VERSION          Override the version from CMakeLists.txt
#   SWMCU_BUILD_DIR        Build directory (default: <repo>/build-wasm)
#   SWMCU_DIST_DIR         Output directory (default: <repo>/dist)
#   SWMCU_WEB_BUILD_TYPE   Release (default), RelWithDebInfo or Debug
#   SWMCU_ENABLE_3D        ON/OFF (default: ON; Quick3D on the web needs WebGL 2 and
#                          a Qt WebAssembly kit that includes the qtquick3d module)
#   SWMCU_WEB_PORT         Port used by --serve (default: 8080)
#
# The script runs on Linux and macOS (and in Git Bash/WSL on Windows).

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=../packaging/common/common.sh
. "${SCRIPT_DIR}/../packaging/common/common.sh"

usage() {
    cat <<EOF
Usage: $(basename "$0") [options]

Build swmcu for WebAssembly and assemble dist/swmcu-web/.

Options:
  --build-dir DIR     Build directory (default: \$SWMCU_BUILD_DIR or <repo>/build-wasm)
  --dist-dir DIR      Output directory (default: \$SWMCU_DIST_DIR or <repo>/dist)
  --version VER       Override the version read from CMakeLists.txt
  --build-type TYPE   Release (default), RelWithDebInfo or Debug
  --skip-build        Reuse an existing build directory
  --reconfigure       Force CMake to re-run configuration
  --serve             Start the local COOP/COEP web server after packaging
  -h, --help          Show this help

Environment: QT_WASM_PATH (or QT_ROOT_DIR), QT_HOST_PATH, EMSDK, SWMCU_VERSION,
SWMCU_BUILD_DIR, SWMCU_DIST_DIR, SWMCU_WEB_BUILD_TYPE, SWMCU_ENABLE_3D,
SWMCU_WEB_PORT.
EOF
}

BUILD_DIR="${SWMCU_BUILD_DIR:-${SWMCU_REPO_ROOT}/build-wasm}"
DIST_DIR="$(swmcu_dist_dir)"
VERSION="$(swmcu_version)"
BUILD_TYPE="${SWMCU_WEB_BUILD_TYPE:-Release}"
SKIP_BUILD=0
RECONFIGURE=0
SERVE=0

while [ "$#" -gt 0 ]; do
    case "$1" in
        --build-dir) BUILD_DIR="$2"; shift 2 ;;
        --dist-dir) DIST_DIR="$2"; shift 2 ;;
        --version) VERSION="$2"; shift 2 ;;
        --build-type) BUILD_TYPE="$2"; shift 2 ;;
        --skip-build) SKIP_BUILD=1; shift ;;
        --reconfigure) RECONFIGURE=1; shift ;;
        --serve) SERVE=1; shift ;;
        -h|--help) usage; exit 0 ;;
        *) swmcu_die "unknown option: $1 (try --help)" ;;
    esac
done

case "${BUILD_TYPE}" in
    Release|RelWithDebInfo|Debug) ;;
    *) swmcu_die "build type must be Release, RelWithDebInfo or Debug (got: ${BUILD_TYPE})" ;;
esac

swmcu_require_cmd cmake "install CMake 3.21 or newer"
QT_WASM_PATH="$(swmcu_qt_prefix QT_WASM_PATH "Qt for WebAssembly" 0)"
QT_CMAKE="${QT_WASM_PATH}/bin/qt-cmake"
[ -x "${QT_CMAKE}" ] || swmcu_die "qt-cmake not found in Qt for WebAssembly kit: ${QT_CMAKE}"
swmcu_log "Qt for WebAssembly kit: ${QT_WASM_PATH}"
swmcu_log "version: ${VERSION}; build type: ${BUILD_TYPE}"

# --- Emscripten toolchain ---------------------------------------------------
if ! command -v em++ >/dev/null 2>&1; then
    if [ -n "${EMSDK:-}" ] && [ -f "${EMSDK}/emsdk_env.sh" ]; then
        swmcu_log "sourcing Emscripten environment from ${EMSDK}/emsdk_env.sh"
        set +u
        # shellcheck disable=SC1090
        . "${EMSDK}/emsdk_env.sh" >/dev/null 2>&1 || true
        set -u
    fi
fi
if command -v em++ >/dev/null 2>&1; then
    swmcu_log "Emscripten: $(em++ --version 2>/dev/null | head -n 1)"
    swmcu_log "note: Qt binary packages are built with a specific Emscripten version (Qt 6.8: 3.1.56); use the matching emsdk for your Qt kit."
else
    swmcu_die "em++ not found. Install Emscripten (Qt 6.8 expects emsdk 3.1.56), run 'source <emsdk>/emsdk_env.sh', or set EMSDK to the emsdk root."
fi

# --- Build -----------------------------------------------------------------
if [ "${SKIP_BUILD}" -ne 1 ]; then
    mkdir -p "${BUILD_DIR}"
    if [ "${RECONFIGURE}" -eq 1 ] || [ ! -f "${BUILD_DIR}/CMakeCache.txt" ]; then
        GEN_ARGS=()
        if command -v ninja >/dev/null 2>&1; then
            GEN_ARGS=(-G Ninja)
        fi
        CONFIGURE_ARGS=(
            -S "${SWMCU_REPO_ROOT}"
            -B "${BUILD_DIR}"
            -DCMAKE_BUILD_TYPE="${BUILD_TYPE}"
            -DSWMCU_ENABLE_3D="${SWMCU_ENABLE_3D:-ON}"
            -DSWMCU_BUILD_TESTS=OFF
        )
        if [ -n "${QT_HOST_PATH:-}" ]; then
            CONFIGURE_ARGS+=("-DQT_HOST_PATH=${QT_HOST_PATH}")
        fi
        swmcu_run "${QT_CMAKE}" ${GEN_ARGS[@]+"${GEN_ARGS[@]}"} "${CONFIGURE_ARGS[@]}"
    else
        swmcu_log "reusing existing build directory: ${BUILD_DIR}"
    fi
    swmcu_run cmake --build "${BUILD_DIR}" --parallel
else
    swmcu_log "skipping build (--skip-build)"
fi

# --- Locate generated WebAssembly artifacts --------------------------------
GEN_HTML="$(find "${BUILD_DIR}" -maxdepth 4 -type f -name 'swmcu.html' 2>/dev/null | head -n 1 || true)"
if [ -z "${GEN_HTML}" ]; then
    swmcu_warn "swmcu.html not found under ${BUILD_DIR}; HTML files present:"
    find "${BUILD_DIR}" -maxdepth 3 -type f -name '*.html' 2>/dev/null | head -n 10 >&2 || true
    swmcu_die "could not find the generated swmcu.html; make sure the swmcu target uses qt_add_executable()"
fi
HTML_DIR="$(cd "$(dirname "${GEN_HTML}")" && pwd)"
APP_NAME="$(basename "${GEN_HTML}" .html)"
swmcu_log "generated WebAssembly output: ${HTML_DIR}"

if [ ! -f "${HTML_DIR}/${APP_NAME}.wasm" ]; then
    swmcu_die "missing ${HTML_DIR}/${APP_NAME}.wasm; the WebAssembly link step did not complete"
fi
if [ ! -f "${HTML_DIR}/qtloader.js" ]; then
    swmcu_die "missing ${HTML_DIR}/qtloader.js; rebuild the swmcu target with the Qt WebAssembly kit"
fi

WEB_OUT="${DIST_DIR}/swmcu-web"
rm -rf "${WEB_OUT}"
mkdir -p "${WEB_OUT}"

# Copy the runtime files emitted next to the generated HTML page.
find "${HTML_DIR}" -maxdepth 1 -type f \
    \( -name "${APP_NAME}*.js" -o -name "${APP_NAME}*.wasm" -o -name "${APP_NAME}*.data" \
       -o -name 'qtloader.js' -o -name 'qtlogo.svg' \
       -o -name 'qt_plugins.json' -o -name 'qt_qml_imports.json' \) \
    -exec cp -f {} "${WEB_OUT}/" \;
cp -f "${GEN_HTML}" "${WEB_OUT}/${APP_NAME}.html"

# --- Render the custom loading page ---------------------------------------
EXPORT_NAME="$(sed -nE 's/.*entryFunction:[[:space:]]*window\.([A-Za-z0-9_$]+).*/\1/p' "${GEN_HTML}" | head -n 1 || true)"
if [ -z "${EXPORT_NAME}" ]; then
    EXPORT_NAME="${APP_NAME}_entry"
    swmcu_warn "could not detect the Emscripten entry function; assuming '${EXPORT_NAME}'"
fi
PRELOAD_LINE="$(grep -oE 'preload: \[[^]]*\]' "${GEN_HTML}" | head -n 1 || true)"
PRELOAD=""
if [ -n "${PRELOAD_LINE}" ]; then
    PRELOAD="${PRELOAD_LINE},"
fi
swmcu_log "entry function: ${EXPORT_NAME}; preload: ${PRELOAD_LINE:-none}"

sed -e "s|@APPNAME@|${APP_NAME}|g" \
    -e "s|@APPEXPORTNAME@|${EXPORT_NAME}|g" \
    -e "s|@PRELOAD@|${PRELOAD}|g" \
    "${SWMCU_REPO_ROOT}/packaging/web/shell.html" > "${WEB_OUT}/index.html"

# --- Supporting files ------------------------------------------------------
cp -f "${SWMCU_REPO_ROOT}/packaging/web/serve.py" "${WEB_OUT}/serve.py"
chmod +x "${WEB_OUT}/serve.py"
if [ -f "${SWMCU_REPO_ROOT}/LICENSE" ]; then
    cp -f "${SWMCU_REPO_ROOT}/LICENSE" "${WEB_OUT}/LICENSE"
fi
if [ -f "${SWMCU_REPO_ROOT}/resources/icons/swmcu-512.png" ]; then
    cp -f "${SWMCU_REPO_ROOT}/resources/icons/swmcu-512.png" "${WEB_OUT}/favicon.png"
fi

cat > "${WEB_OUT}/README.txt" <<EOF
swmcu ${VERSION} for the web (WebAssembly)
==========================================

Files:
  index.html     swmcu loading page (uses swmcu.js + qtloader.js)
  swmcu.html     Qt-generated default loading page (fallback)
  swmcu.js       Emscripten JavaScript runtime
  swmcu.wasm     WebAssembly application + Qt runtime
  qtloader.js    Qt loader API
  serve.py       local static server with COOP/COEP headers

Serve locally (a web server is required; file:// URLs do not work):

  python3 serve.py
  # then open http://localhost:8080/

The server sends Cross-Origin-Opener-Policy: same-origin and
Cross-Origin-Embedder-Policy: require-corp, which are required for
SharedArrayBuffer when the bundle is built with Qt's multi-threaded
WebAssembly kit. Single-threaded builds work without those headers.

For production:
  - serve these static files over HTTPS;
  - serve .wasm with Content-Type: application/wasm;
  - pre-compress .wasm with gzip or brotli and enable static compression;
  - add the COOP/COEP headers above if you use a multi-threaded build;
  - WebGL 2 is required when swmcu was built with SWMCU_ENABLE_3D=ON.
EOF

# --- Optional zip archive --------------------------------------------------
ZIP_PATH="${DIST_DIR}/swmcu-${VERSION}-web.zip"
rm -f "${ZIP_PATH}"
if command -v zip >/dev/null 2>&1; then
    ( cd "${DIST_DIR}" && zip -qry "${ZIP_PATH}" swmcu-web )
    swmcu_log "created ${ZIP_PATH}"
elif command -v python3 >/dev/null 2>&1; then
    ( cd "${DIST_DIR}" && python3 -m zipfile -c "${ZIP_PATH}" swmcu-web )
    swmcu_log "created ${ZIP_PATH}"
else
    swmcu_warn "neither zip nor python3 found; skipping ${ZIP_PATH} (dist/swmcu-web/ is ready to deploy)"
fi

# --- Summary ---------------------------------------------------------------
WASM_SIZE="$(du -h "${WEB_OUT}/${APP_NAME}.wasm" 2>/dev/null | awk '{print $1}' || true)"
swmcu_log "web bundle: ${WEB_OUT} (wasm: ${WASM_SIZE:-unknown})"
swmcu_log "serve locally with: python3 \"${WEB_OUT}/serve.py\" --port ${SWMCU_WEB_PORT:-8080}"

if [ "${SERVE}" -eq 1 ]; then
    swmcu_require_cmd python3 "Python 3 is required for the local web server"
    exec python3 "${WEB_OUT}/serve.py" --port "${SWMCU_WEB_PORT:-8080}"
fi
