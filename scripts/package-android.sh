#!/usr/bin/env bash
# Build and package swmcu for Android (Qt 6.8+ for Android).
#
# Artifacts (default: <repo>/dist):
#   swmcu-<version>-android-<abi>-debug.apk        signed with the debug keystore
#   swmcu-<version>-android-<abi>-release.apk      signed with the configured release keystore
#   swmcu-<version>-android-<abi>-release.aab      Android App Bundle (with --aab)
#
# Environment:
#   QT_ANDROID_PATH            Qt for Android kit prefix (e.g. <Qt>/6.8.3/android_arm64_v8a)
#   QT_ROOT_DIR                Fallback for QT_ANDROID_PATH
#   ANDROID_SDK_ROOT           Android SDK (fallback: ANDROID_HOME)
#   ANDROID_NDK_ROOT           Android NDK (fallback: ANDROID_NDK_HOME, then newest $SDK/ndk/*)
#   JAVA_HOME                  JDK 17+ (fallback: java on PATH)
#   QT_HOST_PATH               Optional host Qt prefix for kits that need it
#   SWMCU_VERSION              Override the version from CMakeLists.txt
#   SWMCU_BUILD_DIR            Build directory (default: <repo>/build-android)
#   SWMCU_DIST_DIR             Output directory (default: <repo>/dist)
#   SWMCU_ANDROID_BUILD_TYPE   Debug (default) or Release
#   SWMCU_ANDROID_ABIS         Semicolon-separated ABI list for multi-ABI builds (e.g. "arm64-v8a;x86_64")
#   SWMCU_ANDROID_ALL_ABIS     1 to enable QT_ANDROID_BUILD_ALL_ABIS auto-detection
#   SWMCU_ANDROID_PACKAGE      Expected package name for verification (default: org.swmcu.swmcu)
#   SWMCU_ENABLE_3D            ON/OFF (default: ON)
#
# Release signing (Qt standard environment variables):
#   QT_ANDROID_KEYSTORE_PATH   Path to the .jks/.keystore file
#   QT_ANDROID_KEYSTORE_ALIAS  Key alias
#   QT_ANDROID_KEYSTORE_STORE_PASS  Keystore password
#   QT_ANDROID_KEYSTORE_KEY_PASS    Key password
#   SWMCU_ANDROID_ALLOW_UNSIGNED=1  Build an unsigned release package without keystore env vars
#
# The script must run on Linux or macOS with bash; Windows users can run it from
# WSL or Git Bash.

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=../packaging/common/common.sh
. "${SCRIPT_DIR}/../packaging/common/common.sh"

usage() {
    cat <<EOF
Usage: $(basename "$0") [options]

Build swmcu for Android and copy the APK/AAB into the dist directory.

Options:
$(swmcu_print_common_options)
  --release               Build a release package (requires keystore environment variables)
  --debug                 Build a debug package (default; signed with the debug keystore)
  --aab                   Build an Android App Bundle (.aab) instead of an APK; implies release
  --all-abis              Enable QT_ANDROID_BUILD_ALL_ABIS (Qt Online Installer multi-kit layout)
  --abis LIST             Semicolon-separated ABI list, e.g. "arm64-v8a;x86_64"
  --host-qt PATH          Host Qt prefix (overrides QT_HOST_PATH)

Environment: QT_ANDROID_PATH (or QT_ROOT_DIR), ANDROID_SDK_ROOT (or ANDROID_HOME),
ANDROID_NDK_ROOT (or ANDROID_NDK_HOME), JAVA_HOME, QT_HOST_PATH, SWMCU_VERSION,
SWMCU_BUILD_DIR, SWMCU_DIST_DIR, SWMCU_ANDROID_BUILD_TYPE, SWMCU_ANDROID_ABIS,
SWMCU_ANDROID_ALL_ABIS, SWMCU_ENABLE_3D, QT_ANDROID_KEYSTORE_PATH,
QT_ANDROID_KEYSTORE_ALIAS, QT_ANDROID_KEYSTORE_STORE_PASS, QT_ANDROID_KEYSTORE_KEY_PASS,
SWMCU_ANDROID_ALLOW_UNSIGNED.
EOF
}

BUILD_DIR="${SWMCU_BUILD_DIR:-${SWMCU_REPO_ROOT}/build-android}"
DIST_DIR="$(swmcu_dist_dir)"
VERSION="$(swmcu_version)"
BUILD_TYPE="${SWMCU_ANDROID_BUILD_TYPE:-Debug}"
BUILD_AAB=0
ALL_ABIS=0
ABIS="${SWMCU_ANDROID_ABIS:-}"
HOST_QT="${QT_HOST_PATH:-}"
SKIP_BUILD=0
RECONFIGURE=0

while [ "$#" -gt 0 ]; do
    case "$1" in
        --build-dir) BUILD_DIR="$2"; shift 2 ;;
        --dist-dir) DIST_DIR="$2"; shift 2 ;;
        --version) VERSION="$2"; shift 2 ;;
        --release) BUILD_TYPE="Release"; shift ;;
        --debug) BUILD_TYPE="Debug"; shift ;;
        --aab) BUILD_AAB=1; shift ;;
        --all-abis) ALL_ABIS=1; shift ;;
        --abis) ABIS="$2"; shift 2 ;;
        --host-qt) HOST_QT="$2"; shift 2 ;;
        --skip-build) SKIP_BUILD=1; shift ;;
        --reconfigure) RECONFIGURE=1; shift ;;
        -h|--help) usage; exit 0 ;;
        *) swmcu_die "unknown option: $1 (try --help)" ;;
    esac
done

case "${BUILD_TYPE}" in
    Debug|Release) ;;
    *) swmcu_die "build type must be Debug or Release (got: ${BUILD_TYPE})" ;;
esac
if [ "${BUILD_AAB}" -eq 1 ]; then
    BUILD_TYPE="Release"
fi

HOST_OS="$(uname -s)"
case "${HOST_OS}" in
    Linux|Darwin) ;;
    *) swmcu_die "Android packaging must run on Linux or macOS (or WSL/Git Bash); current host: ${HOST_OS}" ;;
esac

swmcu_require_cmd cmake "install CMake 3.21 or newer"

# --- Qt for Android kit ----------------------------------------------------
QT_ANDROID_PATH="${QT_ANDROID_PATH:-${QT_ROOT_DIR:-}}"
if [ -z "${QT_ANDROID_PATH}" ]; then
    swmcu_die "Qt for Android kit not found. Set QT_ANDROID_PATH (e.g. <Qt>/6.8.3/android_arm64_v8a) or QT_ROOT_DIR."
fi
[ -d "${QT_ANDROID_PATH}" ] || swmcu_die "QT_ANDROID_PATH does not exist: ${QT_ANDROID_PATH}"
QT_ANDROID_PATH="$(cd "${QT_ANDROID_PATH}" && pwd)"
QT_CMAKE="${QT_ANDROID_PATH}/bin/qt-cmake"
[ -x "${QT_CMAKE}" ] || swmcu_die "qt-cmake not found in Qt for Android kit: ${QT_CMAKE}"

# --- Android SDK / NDK / JDK ----------------------------------------------
ANDROID_SDK_ROOT="${ANDROID_SDK_ROOT:-${ANDROID_HOME:-}}"
if [ -z "${ANDROID_SDK_ROOT}" ]; then
    swmcu_die "Android SDK not found. Set ANDROID_SDK_ROOT (or ANDROID_HOME)."
fi
[ -d "${ANDROID_SDK_ROOT}" ] || swmcu_die "ANDROID_SDK_ROOT does not exist: ${ANDROID_SDK_ROOT}"
ANDROID_SDK_ROOT="$(cd "${ANDROID_SDK_ROOT}" && pwd)"

ANDROID_NDK_ROOT="${ANDROID_NDK_ROOT:-${ANDROID_NDK_HOME:-}}"
if [ -z "${ANDROID_NDK_ROOT}" ] && [ -d "${ANDROID_SDK_ROOT}/ndk" ]; then
    ANDROID_NDK_ROOT="$(ls -1d "${ANDROID_SDK_ROOT}"/ndk/* 2>/dev/null | sort -V | tail -n 1 || true)"
    if [ -n "${ANDROID_NDK_ROOT}" ]; then
        swmcu_warn "ANDROID_NDK_ROOT not set; using newest installed NDK: ${ANDROID_NDK_ROOT}"
    fi
fi
if [ -z "${ANDROID_NDK_ROOT}" ] || [ ! -d "${ANDROID_NDK_ROOT}" ]; then
    swmcu_die "Android NDK not found. Set ANDROID_NDK_ROOT (or ANDROID_NDK_HOME)."
fi
ANDROID_NDK_ROOT="$(cd "${ANDROID_NDK_ROOT}" && pwd)"
export ANDROID_SDK_ROOT ANDROID_NDK_ROOT
export ANDROID_HOME="${ANDROID_SDK_ROOT}"
export ANDROID_NDK_HOME="${ANDROID_NDK_ROOT}"

JAVA_BIN=""
if [ -n "${JAVA_HOME:-}" ] && [ -x "${JAVA_HOME}/bin/java" ]; then
    JAVA_BIN="${JAVA_HOME}/bin/java"
    export PATH="${JAVA_HOME}/bin:${PATH}"
elif command -v java >/dev/null 2>&1; then
    JAVA_BIN="$(command -v java)"
else
    swmcu_warn "java not found; set JAVA_HOME to a JDK 17+ installation for Qt 6.8 Android builds"
fi
if [ -n "${JAVA_BIN}" ]; then
    JAVA_VERSION_LINE="$("${JAVA_BIN}" -version 2>&1 | head -n 1 || true)"
    JAVA_MAJOR="$(printf '%s\n' "${JAVA_VERSION_LINE}" | sed -nE 's/.*version "([0-9]+).*/\1/p')"
    swmcu_log "Java: ${JAVA_VERSION_LINE}"
    if [ -n "${JAVA_MAJOR}" ] && [ "${JAVA_MAJOR}" -lt 17 ] 2>/dev/null; then
        swmcu_warn "Qt 6.8 for Android requires JDK 17 or newer; detected major version ${JAVA_MAJOR}"
    elif [ -n "${JAVA_MAJOR}" ] && [ "${JAVA_MAJOR}" -gt 21 ] 2>/dev/null; then
        swmcu_warn "detected JDK ${JAVA_MAJOR}; Qt 6.8 kits are tested with JDK 17 and their Gradle/AGP may reject newer JDKs - set JAVA_HOME to a JDK 17 installation if the Gradle step fails"
    fi
fi

NDK_VERSION_NAME="$(basename "${ANDROID_NDK_ROOT}")"
case "${NDK_VERSION_NAME}" in
    26.*|27.*) ;;
    *)
        swmcu_warn "selected NDK ${NDK_VERSION_NAME}; Qt 6.8 kits are built with NDK r26b (26.1.10909125) or r27c (27.2.12479018). Set ANDROID_NDK_ROOT to the NDK matching your Qt kit to avoid missing-symbol errors."
        ;;
esac

swmcu_log "Qt for Android kit: ${QT_ANDROID_PATH}"
swmcu_log "Android SDK: ${ANDROID_SDK_ROOT}"
swmcu_log "Android NDK: ${ANDROID_NDK_ROOT}"
swmcu_log "version: ${VERSION}; build type: ${BUILD_TYPE}; target: $([ "${BUILD_AAB}" -eq 1 ] && echo aab || echo apk)"

# --- Signing configuration -------------------------------------------------
SIGN_ENABLED=0
if [ "${BUILD_TYPE}" = "Release" ]; then
    if [ -n "${QT_ANDROID_KEYSTORE_PATH:-}" ] || [ -n "${QT_ANDROID_KEYSTORE_ALIAS:-}" ] \
        || [ -n "${QT_ANDROID_KEYSTORE_STORE_PASS:-}" ] || [ -n "${QT_ANDROID_KEYSTORE_KEY_PASS:-}" ]; then
        [ -n "${QT_ANDROID_KEYSTORE_PATH:-}" ] && [ -f "${QT_ANDROID_KEYSTORE_PATH}" ] \
            || swmcu_die "QT_ANDROID_KEYSTORE_PATH is missing or does not point to a keystore file"
        [ -n "${QT_ANDROID_KEYSTORE_ALIAS:-}" ] || swmcu_die "QT_ANDROID_KEYSTORE_ALIAS is not set"
        [ -n "${QT_ANDROID_KEYSTORE_STORE_PASS:-}" ] || swmcu_die "QT_ANDROID_KEYSTORE_STORE_PASS is not set"
        [ -n "${QT_ANDROID_KEYSTORE_KEY_PASS:-}" ] || swmcu_die "QT_ANDROID_KEYSTORE_KEY_PASS is not set"
        SIGN_ENABLED=1
        export QT_ANDROID_KEYSTORE_PATH QT_ANDROID_KEYSTORE_ALIAS QT_ANDROID_KEYSTORE_STORE_PASS QT_ANDROID_KEYSTORE_KEY_PASS
    elif [ "${SWMCU_ANDROID_ALLOW_UNSIGNED:-0}" = "1" ]; then
        swmcu_warn "release keystore variables are not set; building an unsigned release package"
    else
        swmcu_die "release builds need QT_ANDROID_KEYSTORE_PATH, QT_ANDROID_KEYSTORE_ALIAS, QT_ANDROID_KEYSTORE_STORE_PASS and QT_ANDROID_KEYSTORE_KEY_PASS (or pass --debug, or SWMCU_ANDROID_ALLOW_UNSIGNED=1)"
    fi
fi

# --- ABI naming for artifacts ---------------------------------------------
ABI_TAG=""
if [ "${ALL_ABIS}" -eq 1 ]; then
    ABI_TAG="universal"
elif [ -n "${ABIS}" ]; then
    case "${ABIS}" in
        *";"*) ABI_TAG="multi" ;;
        *) ABI_TAG="${ABIS}" ;;
    esac
else
    KIT_NAME="$(basename "${QT_ANDROID_PATH}")"
    case "${KIT_NAME}" in
        android_arm64_v8a) ABI_TAG="arm64-v8a" ;;
        android_armv7) ABI_TAG="armeabi-v7a" ;;
        android_x86_64) ABI_TAG="x86_64" ;;
        android_x86) ABI_TAG="x86" ;;
        *) ABI_TAG="arm64-v8a" ;;
    esac
fi

mkdir -p "${DIST_DIR}"

# --- Build -----------------------------------------------------------------
if [ "${SKIP_BUILD}" -ne 1 ]; then
    mkdir -p "${BUILD_DIR}"
    if [ "${RECONFIGURE}" -eq 1 ] || [ ! -f "${BUILD_DIR}/CMakeCache.txt" ]; then
        CONFIGURE_ARGS=(
            -S "${SWMCU_REPO_ROOT}"
            -B "${BUILD_DIR}"
            -G Ninja
            -DCMAKE_BUILD_TYPE="${BUILD_TYPE}"
            -DANDROID_SDK_ROOT="${ANDROID_SDK_ROOT}"
            -DANDROID_NDK_ROOT="${ANDROID_NDK_ROOT}"
            -DSWMCU_ENABLE_3D="${SWMCU_ENABLE_3D:-ON}"
            -DSWMCU_BUILD_TESTS=OFF
        )
        if [ -n "${HOST_QT}" ]; then
            [ -d "${HOST_QT}" ] || swmcu_die "host Qt prefix does not exist: ${HOST_QT}"
            CONFIGURE_ARGS+=("-DQT_HOST_PATH=${HOST_QT}")
        fi
        if [ "${ALL_ABIS}" -eq 1 ]; then
            CONFIGURE_ARGS+=(-DQT_ANDROID_BUILD_ALL_ABIS=ON)
        elif [ -n "${ABIS}" ]; then
            CONFIGURE_ARGS+=("-DQT_ANDROID_ABIS=${ABIS}")
        fi
        if [ "${BUILD_TYPE}" = "Release" ] && [ "${SIGN_ENABLED}" -eq 1 ]; then
            if [ "${BUILD_AAB}" -eq 1 ]; then
                CONFIGURE_ARGS+=(-DQT_ANDROID_SIGN_AAB=ON)
            else
                CONFIGURE_ARGS+=(-DQT_ANDROID_SIGN_APK=ON)
            fi
        fi
        swmcu_run "${QT_CMAKE}" "${CONFIGURE_ARGS[@]}"
    else
        swmcu_log "reusing existing build directory: ${BUILD_DIR}"
    fi

    if [ "${BUILD_AAB}" -eq 1 ]; then
        TARGET="aab"
    else
        TARGET="apk"
    fi
    swmcu_run cmake --build "${BUILD_DIR}" --target "${TARGET}" --parallel
else
    swmcu_log "skipping build (--skip-build)"
fi

# --- Locate and verify the produced artifact ------------------------------
SWMCU_ANDROID_PACKAGE="${SWMCU_ANDROID_PACKAGE:-org.swmcu.swmcu}"
STAGE_PREFIX=""

if [ "${BUILD_AAB}" -eq 1 ]; then
    PRODUCED="$(find "${BUILD_DIR}" -type f -name '*.aab' 2>/dev/null | sort | tail -n 1 || true)"
    if [ -z "${PRODUCED}" ]; then
        swmcu_die "no .aab found under ${BUILD_DIR}; build the aab target first"
    fi
    ARTIFACT="${DIST_DIR}/swmcu-${VERSION}-android-${ABI_TAG}-release.aab"
    copy_artifact() { cp -f "${PRODUCED}" "${ARTIFACT}"; }
else
    PRODUCED=""
    ALL_APKS="$(find "${BUILD_DIR}" -type f -name '*.apk' 2>/dev/null | sort || true)"
    [ -n "${ALL_APKS}" ] || swmcu_die "no .apk found under ${BUILD_DIR}; build the apk target first"
    KIND_DIR="$(printf '%s' "${BUILD_TYPE}" | tr '[:upper:]' '[:lower:]')"
    MATCHES="$(printf '%s\n' "${ALL_APKS}" | grep -E "/${KIND_DIR}/" || true)"
    if [ -z "${MATCHES}" ]; then
        MATCHES="${ALL_APKS}"
    fi
    if [ "${BUILD_TYPE}" = "Release" ]; then
        SIGNED_MATCHES="$(printf '%s\n' "${MATCHES}" | grep -E 'signed[^/]*\.apk$' || true)"
        if [ -n "${SIGNED_MATCHES}" ]; then
            MATCHES="${SIGNED_MATCHES}"
        fi
    fi
    PRODUCED="$(printf '%s\n' "${MATCHES}" | tail -n 1)"
    ARTIFACT="${DIST_DIR}/swmcu-${VERSION}-android-${ABI_TAG}-$(printf '%s' "${BUILD_TYPE}" | tr '[:upper:]' '[:lower:]').apk"
    copy_artifact() { cp -f "${PRODUCED}" "${ARTIFACT}"; }
fi

copy_artifact
swmcu_log "created ${ARTIFACT}"

# --- Optional verification with Android build-tools -----------------------
BUILD_TOOLS_BIN=""
if [ -d "${ANDROID_SDK_ROOT}/build-tools" ]; then
    BUILD_TOOLS_BIN="$(ls -1d "${ANDROID_SDK_ROOT}"/build-tools/* 2>/dev/null | sort -V | tail -n 1 || true)"
fi

if [ "${BUILD_AAB}" -ne 1 ]; then
    AAPT2="${BUILD_TOOLS_BIN}/aapt2"
    if [ -x "${AAPT2}" ]; then
        BADGING="$("${AAPT2}" dump badging "${ARTIFACT}" 2>/dev/null | head -n 1 || true)"
        if [ -n "${BADGING}" ]; then
            swmcu_log "APK badging: ${BADGING}"
            case "${BADGING}" in
                *"name='${SWMCU_ANDROID_PACKAGE}'"*) ;;
                *) swmcu_warn "APK package name does not match ${SWMCU_ANDROID_PACKAGE}; set QT_ANDROID_PACKAGE_NAME on the swmcu target" ;;
            esac
            case "${BADGING}" in
                *"versionName='${VERSION}'"*) ;;
                *) swmcu_warn "APK versionName does not match ${VERSION}; set QT_ANDROID_VERSION_NAME/QT_ANDROID_VERSION_CODE on the swmcu target" ;;
            esac
        fi
    fi

    APKSIGNER="${BUILD_TOOLS_BIN}/apksigner"
    if [ -x "${APKSIGNER}" ]; then
        if "${APKSIGNER}" verify "${ARTIFACT}" >/dev/null 2>&1; then
            swmcu_log "APK signature verified with apksigner"
        else
            swmcu_warn "apksigner could not verify the APK signature (unsigned release build?)"
        fi
    fi
fi

swmcu_log "done. Artifact: ${ARTIFACT}"
if [ "${BUILD_TYPE}" = "Debug" ]; then
    swmcu_log "debug APK is signed with the automatically generated Android debug keystore; install with: adb install -r \"${ARTIFACT}\""
elif [ "${SIGN_ENABLED}" -eq 1 ]; then
    swmcu_log "release package is signed with the configured keystore; install with: adb install -r \"${ARTIFACT}\""
else
    swmcu_log "unsigned release package; sign it before installing or uploading"
fi
