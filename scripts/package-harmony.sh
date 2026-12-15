#!/usr/bin/env bash
# Build and package swmcu for HarmonyOS NEXT (Qt 6.12+ for HarmonyOS, tech preview).
#
# Artifacts (default: <repo>/dist):
#   swmcu-<version>-harmony-debug-<signed|unsigned>.hap
#   swmcu-<version>-harmony-release-<signed|unsigned>.hap
#
# Environment:
#   QT_HARMONY_PATH            Qt for HarmonyOS kit prefix (fallback: QT_HARMONYOS_PATH, QT_ROOT_DIR)
#   QT_HOST_PATH               Host Qt prefix (default: sibling macos/gcc_64/msvc2022_64 kit)
#   OHOS_SDK_ROOT              OpenHarmony/HarmonyOS SDK root (fallback: DEVECO_SDK_HOME/default)
#   DEVECO_SDK_HOME            DevEco Studio SDK home (fallback: derived from OHOS_SDK_ROOT)
#   QT_HARMONYOS_HVIGOR        Path to hvigorw (fallback: PATH, then standard DevEco/CLI locations)
#   SWMCU_VERSION              Override the version from CMakeLists.txt
#   SWMCU_BUILD_DIR            Build directory (default: <repo>/build-harmony)
#   SWMCU_DIST_DIR             Output directory (default: <repo>/dist)
#   SWMCU_ENABLE_3D            ON/OFF (default: ON)
#   SWMCU_HARMONY_REQUIRE_SIGNING  1 to fail when no signing environment is configured
#
# Signing variables (handled by harmonydeployqt; all-or-nothing):
#   QT_HARMONYOS_SIGNING_CERT_PATH, QT_HARMONYOS_SIGNING_PROFILE,
#   QT_HARMONYOS_SIGNING_STORE_FILE, QT_HARMONYOS_SIGNING_KEY_ALIAS,
#   QT_HARMONYOS_SIGNING_KEY_PASSWORD, QT_HARMONYOS_SIGNING_STORE_PASSWORD
#   or QT_HARMONYOS_SIGNING_PLAIN_KEY_PASSWORD / QT_HARMONYOS_SIGNING_PLAIN_STORE_PASSWORD.
#
# This script must run on Linux or macOS (or WSL/Git Bash); it requires a Qt for
# HarmonyOS 6.12+ kit, the OpenHarmony SDK and hvigor. HarmonyOS support is in
# technology preview; see docs/PACKAGING.md and packaging/harmony/README.md.

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=../packaging/common/common.sh
. "${SCRIPT_DIR}/../packaging/common/common.sh"

usage() {
    cat <<EOF
Usage: $(basename "$0") [options]

Build swmcu for HarmonyOS NEXT and copy the HAP into the dist directory.

Options:
  --release              Build a release HAP (default: debug)
  --debug                Build a debug HAP (default)
  --sdk-root PATH        OpenHarmony/HarmonyOS SDK root (overrides OHOS_SDK_ROOT)
  --hvigor PATH          Path to hvigorw (overrides QT_HARMONYOS_HVIGOR)
  --build-dir DIR        Build directory (default: \$SWMCU_BUILD_DIR or <repo>/build-harmony)
  --dist-dir DIR         Output directory (default: \$SWMCU_DIST_DIR or <repo>/dist)
  --version VER          Override the version read from CMakeLists.txt
  --reconfigure          Force CMake to re-run configuration
  -h, --help             Show this help

Environment: QT_HARMONY_PATH (or QT_HARMONYOS_PATH / QT_ROOT_DIR), QT_HOST_PATH,
OHOS_SDK_ROOT, DEVECO_SDK_HOME, QT_HARMONYOS_HVIGOR, SWMCU_VERSION,
SWMCU_BUILD_DIR, SWMCU_DIST_DIR, SWMCU_ENABLE_3D, SWMCU_HARMONY_REQUIRE_SIGNING,
and the QT_HARMONYOS_SIGNING_* signing variables.
EOF
}

BUILD_DIR="${SWMCU_BUILD_DIR:-${SWMCU_REPO_ROOT}/build-harmony}"
DIST_DIR="$(swmcu_dist_dir)"
VERSION="$(swmcu_version)"
BUILD_TYPE="debug"
RECONFIGURE=0
SDK_ROOT_ARG="${OHOS_SDK_ROOT:-}"
HVIGOR_ARG="${QT_HARMONYOS_HVIGOR:-${HVIGOR:-}}"

while [ "$#" -gt 0 ]; do
    case "$1" in
        --release) BUILD_TYPE="release"; shift ;;
        --debug) BUILD_TYPE="debug"; shift ;;
        --sdk-root) SDK_ROOT_ARG="$2"; shift 2 ;;
        --hvigor) HVIGOR_ARG="$2"; shift 2 ;;
        --build-dir) BUILD_DIR="$2"; shift 2 ;;
        --dist-dir) DIST_DIR="$2"; shift 2 ;;
        --version) VERSION="$2"; shift 2 ;;
        --reconfigure) RECONFIGURE=1; shift ;;
        -h|--help) usage; exit 0 ;;
        *) swmcu_die "unknown option: $1 (try --help)" ;;
    esac
done

HOST_OS="$(uname -s)"
case "${HOST_OS}" in
    Linux|Darwin) ;;
    *) swmcu_die "HarmonyOS packaging must run on Linux or macOS (or WSL/Git Bash); current host: ${HOST_OS}" ;;
esac

swmcu_require_cmd cmake "install CMake 3.21 or newer"

# --- Qt for HarmonyOS kit --------------------------------------------------
QT_HARMONY_PATH="${QT_HARMONY_PATH:-${QT_HARMONYOS_PATH:-${QT_ROOT_DIR:-}}}"
if [ -z "${QT_HARMONY_PATH}" ]; then
    swmcu_die "Qt for HarmonyOS kit not found. Set QT_HARMONY_PATH to the Qt for HarmonyOS 6.12+ kit prefix."
fi
[ -d "${QT_HARMONY_PATH}" ] || swmcu_die "QT_HARMONY_PATH does not exist: ${QT_HARMONY_PATH}"
QT_HARMONY_PATH="$(cd "${QT_HARMONY_PATH}" && pwd)"
QT_CMAKE="${QT_HARMONY_PATH}/bin/qt-cmake"
[ -x "${QT_CMAKE}" ] || swmcu_die "qt-cmake not found in Qt for HarmonyOS kit: ${QT_CMAKE}"

# Host Qt is needed for harmonydeployqt (a host tool).
if [ -z "${QT_HOST_PATH:-}" ]; then
    for candidate in \
        "$(dirname "${QT_HARMONY_PATH}")/macos" \
        "$(dirname "${QT_HARMONY_PATH}")/gcc_64" \
        "$(dirname "${QT_HARMONY_PATH}")/linux_gcc_64" \
        "$(dirname "${QT_HARMONY_PATH}")/msvc2022_64" \
        "$(dirname "${QT_HARMONY_PATH}")/win64_msvc2022_64"; do
        if [ -d "${candidate}" ]; then
            QT_HOST_PATH="${candidate}"
            break
        fi
    done
fi
if [ -n "${QT_HOST_PATH:-}" ] && [ ! -d "${QT_HOST_PATH}" ]; then
    swmcu_die "QT_HOST_PATH does not exist: ${QT_HOST_PATH}"
fi

# Locate harmonydeployqt (host Qt, kit bin, or PATH).
HARMONYDEPLOYQT=""
for candidate in \
    "${QT_HOST_PATH:-/nonexistent}/bin/harmonydeployqt" \
    "${QT_HOST_PATH:-/nonexistent}/bin/harmonydeployqt6" \
    "${QT_HARMONY_PATH}/bin/harmonydeployqt" \
    "${QT_HARMONY_PATH}/bin/harmonydeployqt6"; do
    if [ -x "${candidate}" ]; then
        HARMONYDEPLOYQT="${candidate}"
        break
    fi
done
if [ -z "${HARMONYDEPLOYQT}" ]; then
    for tool in harmonydeployqt harmonydeployqt6; do
        if command -v "${tool}" >/dev/null 2>&1; then
            HARMONYDEPLOYQT="$(command -v "${tool}")"
            break
        fi
    done
fi
[ -n "${HARMONYDEPLOYQT}" ] || swmcu_die "harmonydeployqt not found. Set QT_HOST_PATH to a host Qt 6.12+ installation that includes harmonydeployqt."

# --- OpenHarmony/HarmonyOS SDK --------------------------------------------
if [ -z "${SDK_ROOT_ARG}" ] && [ -n "${DEVECO_SDK_HOME:-}" ]; then
    if [ -d "${DEVECO_SDK_HOME}/default" ]; then
        SDK_ROOT_ARG="${DEVECO_SDK_HOME}/default"
    elif [ -f "${DEVECO_SDK_HOME}/sdk-pkg.json" ]; then
        SDK_ROOT_ARG="${DEVECO_SDK_HOME}"
    fi
fi
if [ -z "${SDK_ROOT_ARG}" ]; then
    swmcu_die "HarmonyOS SDK not found. Set OHOS_SDK_ROOT (the SDK root, for example <deveco>/sdk/default) or DEVECO_SDK_HOME."
fi
[ -d "${SDK_ROOT_ARG}" ] || swmcu_die "HarmonyOS SDK root does not exist: ${SDK_ROOT_ARG}"
OHOS_SDK_ROOT="$(cd "${SDK_ROOT_ARG}" && pwd)"
export OHOS_SDK_ROOT

if [ -z "${DEVECO_SDK_HOME:-}" ]; then
    if [ "$(basename "${OHOS_SDK_ROOT}")" = "default" ]; then
        DEVECO_SDK_HOME="$(dirname "${OHOS_SDK_ROOT}")"
    elif [ -d "${OHOS_SDK_ROOT}/default" ]; then
        DEVECO_SDK_HOME="${OHOS_SDK_ROOT}"
    else
        DEVECO_SDK_HOME="${OHOS_SDK_ROOT}"
    fi
    export DEVECO_SDK_HOME
fi
if [ -z "${DEVECO_SDK_HOME}" ] || [ ! -d "${DEVECO_SDK_HOME}" ]; then
    swmcu_warn "DEVECO_SDK_HOME is not set or does not exist; hvigor may fail to locate the HarmonyOS SDK"
fi

# --- hvigorw ---------------------------------------------------------------
HVIGOR=""
if [ -n "${HVIGOR_ARG}" ]; then
    [ -x "${HVIGOR_ARG}" ] || swmcu_die "hvigorw is not executable: ${HVIGOR_ARG}"
    HVIGOR="${HVIGOR_ARG}"
fi
if [ -z "${HVIGOR}" ] && command -v hvigorw >/dev/null 2>&1; then
    HVIGOR="$(command -v hvigorw)"
fi
if [ -z "${HVIGOR}" ]; then
    SDK_PARENT="$(dirname "${OHOS_SDK_ROOT}")"
    for candidate in \
        "${SDK_PARENT}/../tools/hvigor/bin/hvigorw" \
        "${SDK_PARENT}/../bin/hvigorw" \
        "${DEVECO_SDK_HOME:-/nonexistent}/../tools/hvigor/bin/hvigorw" \
        "${DEVECO_SDK_HOME:-/nonexistent}/tools/hvigor/bin/hvigorw"; do
        if [ -x "${candidate}" ]; then
            HVIGOR="$(cd "$(dirname "${candidate}")" && pwd)/$(basename "${candidate}")"
            break
        fi
    done
fi
if [ -z "${HVIGOR}" ]; then
    swmcu_die "hvigorw not found. Set QT_HARMONYOS_HVIGOR to the hvigorw script from DevEco Studio or the OpenHarmony command-line tools."
fi
export QT_HARMONYOS_HVIGOR="${HVIGOR}"
swmcu_log "Qt for HarmonyOS kit: ${QT_HARMONY_PATH}"
if [ -n "${QT_HOST_PATH:-}" ]; then
    swmcu_log "host Qt: ${QT_HOST_PATH}"
fi
swmcu_log "harmonydeployqt: ${HARMONYDEPLOYQT}"
swmcu_log "SDK root: ${OHOS_SDK_ROOT} (DEVECO_SDK_HOME=${DEVECO_SDK_HOME:-unset})"
swmcu_log "hvigorw: ${HVIGOR}"
swmcu_log "version: ${VERSION}; build type: ${BUILD_TYPE}"

# --- Signing status (harmonydeployqt reads the environment) -----------------
SIGNING_VARS=(
    QT_HARMONYOS_SIGNING_CERT_PATH
    QT_HARMONYOS_SIGNING_PROFILE
    QT_HARMONYOS_SIGNING_STORE_FILE
    QT_HARMONYOS_SIGNING_KEY_ALIAS
    QT_HARMONYOS_SIGNING_KEY_PASSWORD
    QT_HARMONYOS_SIGNING_STORE_PASSWORD
    QT_HARMONYOS_SIGNING_PLAIN_KEY_PASSWORD
    QT_HARMONYOS_SIGNING_PLAIN_STORE_PASSWORD
)
SIGNING_SET=0
for var in "${SIGNING_VARS[@]}"; do
    eval "signing_value=\${${var}:-}"
    if [ -n "${signing_value}" ]; then SIGNING_SET=1; fi
done
if [ "${SIGNING_SET}" -eq 1 ]; then
    swmcu_log "signing environment detected; harmonydeployqt will sign the HAP"
elif [ "${SWMCU_HARMONY_REQUIRE_SIGNING:-0}" = "1" ]; then
    swmcu_die "SWMCU_HARMONY_REQUIRE_SIGNING=1 but no QT_HARMONYOS_SIGNING_* variables are set"
else
    swmcu_warn "no QT_HARMONYOS_SIGNING_* variables set; the HAP will be unsigned"
fi

# --- Does the template SDK version match the installed SDK? ---------------
SDK_PKG="${DEVECO_SDK_HOME:-}/default/sdk-pkg.json"
TEMPLATE_PROFILE="${SWMCU_REPO_ROOT}/packaging/harmony/build-profile.json5"
if [ -f "${SDK_PKG}" ] && [ -f "${TEMPLATE_PROFILE}" ]; then
    INSTALLED_SDK_VERSION="$(sed -nE 's/.*"platformVersion"[[:space:]]*:[[:space:]]*"([^"]+)".*/\1/p' "${SDK_PKG}" | head -n 1 || true)"
    TEMPLATE_COMPAT="$(sed -nE 's/.*"compatibleSdkVersion"[[:space:]]*:[[:space:]]*"([^"]+)".*/\1/p' "${TEMPLATE_PROFILE}" | head -n 1 || true)"
    if [ -n "${INSTALLED_SDK_VERSION}" ] && [ -n "${TEMPLATE_COMPAT}" ]; then
        INSTALLED_MAJOR="${INSTALLED_SDK_VERSION%%.*}"
        TEMPLATE_MAJOR="${TEMPLATE_COMPAT%%.*}"
        swmcu_log "installed HarmonyOS SDK: ${INSTALLED_SDK_VERSION}; template compatibleSdkVersion: ${TEMPLATE_COMPAT}"
        if [ "${TEMPLATE_MAJOR}" -gt "${INSTALLED_MAJOR}" ] 2>/dev/null; then
            swmcu_warn "template compatibleSdkVersion (${TEMPLATE_COMPAT}) is newer than the installed SDK (${INSTALLED_SDK_VERSION}); update packaging/harmony/build-profile.json5 or set QT_HARMONYOS_COMPATIBLE_SDK_VERSION"
        fi
    fi
fi

mkdir -p "${DIST_DIR}"

# --- Configure -------------------------------------------------------------
if [ "${RECONFIGURE}" -eq 1 ] || [ ! -f "${BUILD_DIR}/CMakeCache.txt" ]; then
    mkdir -p "${BUILD_DIR}"
    CONFIGURE_ARGS=(
        -S "${SWMCU_REPO_ROOT}"
        -B "${BUILD_DIR}"
        -G Ninja
        -DCMAKE_BUILD_TYPE=Release
        -DOHOS_SDK_ROOT="${OHOS_SDK_ROOT}"
        -DSWMCU_ENABLE_3D="${SWMCU_ENABLE_3D:-ON}"
        -DSWMCU_BUILD_TESTS=OFF
    )
    if [ -n "${QT_HOST_PATH:-}" ]; then
        CONFIGURE_ARGS+=("-DQT_HOST_PATH=${QT_HOST_PATH}")
    fi
    swmcu_run "${QT_CMAKE}" "${CONFIGURE_ARGS[@]}"
else
    swmcu_log "reusing existing build directory: ${BUILD_DIR}"
fi

SETTINGS_JSON="${BUILD_DIR}/swmcu-harmony-deployment-settings.json"
if [ ! -f "${SETTINGS_JSON}" ]; then
    swmcu_die "HarmonyOS deployment settings not generated (${SETTINGS_JSON}). Ensure the swmcu target is built with Qt 6.12+ for HarmonyOS and qt_add_executable()."
fi

# --- Build the application binary -----------------------------------------
swmcu_run cmake --build "${BUILD_DIR}" --target swmcu --parallel

# --- Assemble the HAP with harmonydeployqt --------------------------------
HARMONY_OUT="${BUILD_DIR}/harmonyos-build-swmcu"
DEPLOY_ARGS=(
    --input "${SETTINGS_JSON}"
    --output "${HARMONY_OUT}"
    --hvigor "${HVIGOR}"
    --verbose
)
if [ "${BUILD_TYPE}" = "release" ]; then
    DEPLOY_ARGS+=(--release)
fi
if ! "${HARMONYDEPLOYQT}" "${DEPLOY_ARGS[@]}"; then
    swmcu_die "harmonydeployqt failed; see the output above (check the Qt for HarmonyOS kit, OHOS_SDK_ROOT and hvigorw)"
fi

# --- Locate the produced HAP ----------------------------------------------
HAP="$(find "${HARMONY_OUT}" -type f -name '*.hap' 2>/dev/null | sort | grep -E 'signed[^/]*\.hap$' | head -n 1 || true)"
if [ -z "${HAP}" ]; then
    HAP="$(find "${HARMONY_OUT}" -type f -name '*.hap' 2>/dev/null | sort | head -n 1 || true)"
fi
if [ -z "${HAP}" ]; then
    find "${HARMONY_OUT}" -maxdepth 5 -type f 2>/dev/null | head -n 20 >&2 || true
    swmcu_die "no .hap was produced under ${HARMONY_OUT}; check the hvigor output above"
fi

if printf '%s' "$(basename "${HAP}")" | grep -q 'signed'; then
    SIGN_TAG="signed"
else
    SIGN_TAG="unsigned"
fi
ARTIFACT="${DIST_DIR}/swmcu-${VERSION}-harmony-${BUILD_TYPE}-${SIGN_TAG}.hap"
cp -f "${HAP}" "${ARTIFACT}"
swmcu_log "created ${ARTIFACT}"
swmcu_log "HarmonyOS project: ${HARMONY_OUT}"
swmcu_log "install with DevEco Studio, or 'hdc install \"${ARTIFACT}\"' on a connected device"
