#!/usr/bin/env bash
# Build and package swmcu for macOS.
#
# Artifacts (default: <repo>/dist):
#   swmcu-<version>-macos-<arch>.dmg   (or .zip when --format zip / hdiutil is absent)
#
# Environment:
#   QT_MACOS_PATH           Qt for macOS prefix (fallback: QT_ROOT_DIR, qtpaths6 on PATH)
#   SWMCU_VERSION           Override the version from CMakeLists.txt
#   SWMCU_BUILD_DIR         Build directory (default: <repo>/build)
#   SWMCU_DIST_DIR          Output directory (default: <repo>/dist)
#   SWMCU_APP_ID            Bundle id used in docs/logs (default: org.swmcu.swmcu)
#   SWMCU_ENABLE_3D         ON/OFF (default: ON)
#   SWMCU_MACOS_FORMAT      dmg | zip | both (default: dmg, with automatic zip fallback)
#   CODESIGN_IDENTITY       Developer ID Application identity; default is macdeployqt ad-hoc signing
#   SWMCU_SKIP_CODESIGN     1 to pass -no-codesign to macdeployqt
#   SWMCU_HARDENED_RUNTIME  1 to enable the hardened runtime when signing
#   SWMCU_CODESIGN_TIMESTAMP 1 to include a secure timestamp when signing
#   SWMCU_ENTITLEMENTS      Optional entitlements plist for an additional codesign pass
#   SWMCU_APPSTORE_COMPLIANT 1 to pass -appstore-compliant to macdeployqt
#   SWMCU_NOTARY_PROFILE    notarytool keychain profile; when set, the DMG is notarized and stapled
#
# This script only runs on macOS (it needs macdeployqt, hdiutil and codesign).

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=../packaging/common/common.sh
. "${SCRIPT_DIR}/../packaging/common/common.sh"

usage() {
    cat <<EOF
Usage: $(basename "$0") [options]

Build swmcu and create a macOS disk image (or zip archive).

Options:
$(swmcu_print_common_options)
  --format FORMAT     dmg | zip | both (default: \$SWMCU_MACOS_FORMAT or dmg)
  --app PATH          Use an existing .app bundle instead of building
  --no-sign           Do not code sign (ad-hoc or identity)
  --identity IDENT    Codesign identity (default: \$CODESIGN_IDENTITY; empty = ad-hoc)

Environment: QT_MACOS_PATH (or QT_ROOT_DIR), SWMCU_VERSION, SWMCU_BUILD_DIR,
SWMCU_DIST_DIR, SWMCU_ENABLE_3D, SWMCU_MACOS_FORMAT, CODESIGN_IDENTITY,
SWMCU_HARDENED_RUNTIME, SWMCU_CODESIGN_TIMESTAMP, SWMCU_ENTITLEMENTS,
SWMCU_APPSTORE_COMPLIANT, SWMCU_NOTARY_PROFILE.
EOF
}

BUILD_DIR="$(swmcu_build_dir)"
DIST_DIR="$(swmcu_dist_dir)"
VERSION="$(swmcu_version)"
APP_ID="$(swmcu_app_id)"
ARCH="$(swmcu_host_arch)"
FORMAT="${SWMCU_MACOS_FORMAT:-dmg}"
SKIP_BUILD=0
RECONFIGURE=0
APP_PATH=""
SKIP_CODESIGN=0
if [ "${SWMCU_SKIP_CODESIGN:-0}" = "1" ]; then SKIP_CODESIGN=1; fi
IDENTITY="${CODESIGN_IDENTITY:-}"

while [ "$#" -gt 0 ]; do
    case "$1" in
        --build-dir) BUILD_DIR="$2"; shift 2 ;;
        --dist-dir) DIST_DIR="$2"; shift 2 ;;
        --version) VERSION="$2"; shift 2 ;;
        --format) FORMAT="$2"; shift 2 ;;
        --app) APP_PATH="$2"; shift 2 ;;
        --identity) IDENTITY="$2"; shift 2 ;;
        --app-id) APP_ID="$2"; shift 2 ;;
        --skip-build) SKIP_BUILD=1; shift ;;
        --reconfigure) RECONFIGURE=1; shift ;;
        --no-sign) SKIP_CODESIGN=1; shift ;;
        -h|--help) usage; exit 0 ;;
        *) swmcu_die "unknown option: $1 (try --help)" ;;
    esac
done

case "${FORMAT}" in
    dmg|zip|both) ;;
    *) swmcu_die "--format must be dmg, zip or both (got: ${FORMAT})" ;;
esac

if [ "$(uname -s)" != "Darwin" ]; then
    swmcu_die "macOS packaging must run on macOS (Darwin); current host: $(uname -s)"
fi

swmcu_require_cmd cmake "install CMake 3.21 or newer"
swmcu_require_cmd plutil "macOS system tool"
swmcu_require_cmd codesign "macOS system tool"

QT_PREFIX="$(swmcu_qt_prefix QT_MACOS_PATH "Qt for macOS")"
swmcu_log "Qt prefix: ${QT_PREFIX}"
swmcu_log "Version: ${VERSION}; app id: ${APP_ID}; arch: ${ARCH}"

mkdir -p "${DIST_DIR}"

# ---------------------------------------------------------------------------
# 1. Build (unless an existing bundle was supplied or --skip-build was used)
# ---------------------------------------------------------------------------
if [ -n "${APP_PATH}" ]; then
    [ -d "${APP_PATH}" ] || swmcu_die "--app path is not a directory: ${APP_PATH}"
    SKIP_BUILD=1
fi

if [ "${SKIP_BUILD}" -ne 1 ]; then
    mkdir -p "${BUILD_DIR}"
    if [ "${RECONFIGURE}" -eq 1 ] || [ ! -f "${BUILD_DIR}/CMakeCache.txt" ]; then
        QT_CMAKE="${QT_PREFIX}/bin/qt-cmake"
        if [ -x "${QT_CMAKE}" ]; then
            swmcu_run "${QT_CMAKE}" -S "${SWMCU_REPO_ROOT}" -B "${BUILD_DIR}" -G Ninja \
                -DCMAKE_BUILD_TYPE=Release \
                -DSWMCU_ENABLE_3D="${SWMCU_ENABLE_3D:-ON}" \
                -DSWMCU_BUILD_TESTS="${SWMCU_PACKAGE_BUILD_TESTS:-OFF}"
        else
            swmcu_run cmake -S "${SWMCU_REPO_ROOT}" -B "${BUILD_DIR}" -G Ninja \
                -DCMAKE_BUILD_TYPE=Release \
                -DCMAKE_PREFIX_PATH="${QT_PREFIX}" \
                -DSWMCU_ENABLE_3D="${SWMCU_ENABLE_3D:-ON}" \
                -DSWMCU_BUILD_TESTS="${SWMCU_PACKAGE_BUILD_TESTS:-OFF}"
        fi
    else
        swmcu_log "reusing existing build directory: ${BUILD_DIR}"
    fi
    swmcu_run cmake --build "${BUILD_DIR}" --parallel
fi

# ---------------------------------------------------------------------------
# 2. Locate the application bundle
# ---------------------------------------------------------------------------
if [ -z "${APP_PATH}" ]; then
    for candidate in \
        "${BUILD_DIR}/swmcu.app" \
        "${BUILD_DIR}/Release/swmcu.app" \
        "${BUILD_DIR}/RelWithDebInfo/swmcu.app" \
        "${BUILD_DIR}/bin/swmcu.app" \
        "${BUILD_DIR}/bin/Release/swmcu.app"; do
        if [ -d "${candidate}" ]; then
            APP_PATH="${candidate}"
            break
        fi
    done
fi
if [ -z "${APP_PATH}" ] || [ ! -d "${APP_PATH}" ]; then
    swmcu_die "could not find swmcu.app under ${BUILD_DIR}; build the app first or pass --app PATH"
fi
APP_PATH="$(cd "${APP_PATH}" && pwd)"
swmcu_log "application bundle: ${APP_PATH}"

APP_NAME="$(basename "${APP_PATH}" .app)"
EXECUTABLE="${APP_PATH}/Contents/MacOS/${APP_NAME}"

# ---------------------------------------------------------------------------
# 3. Icon and Info.plist sanity checks
# ---------------------------------------------------------------------------
ICON_SRC="${SWMCU_REPO_ROOT}/resources/icons/swmcu.icns"
if [ -f "${ICON_SRC}" ]; then
    mkdir -p "${APP_PATH}/Contents/Resources"
    if [ ! -f "${APP_PATH}/Contents/Resources/swmcu.icns" ] || [ "${SWMCU_FORCE_ICON:-0}" = "1" ]; then
        cp -f "${ICON_SRC}" "${APP_PATH}/Contents/Resources/swmcu.icns"
        swmcu_log "copied app icon into Contents/Resources/swmcu.icns"
    fi
else
    swmcu_warn "resources/icons/swmcu.icns not found; the bundle keeps its default icon"
fi

PLIST="${APP_PATH}/Contents/Info.plist"
[ -f "${PLIST}" ] || swmcu_die "missing Info.plist in bundle: ${PLIST}"
plutil -lint "${PLIST}" >/dev/null || swmcu_die "Info.plist failed plutil validation"

plist_value() {
    plutil -extract "$1" raw -o - "${PLIST}" 2>/dev/null || true
}

BUNDLE_ID="$(plist_value CFBundleIdentifier)"
BUNDLE_EXEC="$(plist_value CFBundleExecutable)"
BUNDLE_CATEGORY="$(plist_value LSApplicationCategoryType)"

# Fallback: if the target was built without MACOSX_BUNDLE_INFO_PLIST pointing at
# packaging/macos/Info.plist.in, render our template with the values we know.
if [ -z "${BUNDLE_ID}" ] || [ -z "${BUNDLE_CATEGORY}" ]; then
    swmcu_warn "Info.plist is missing CFBundleIdentifier or LSApplicationCategoryType; applying packaging/macos/Info.plist.in"
    if [ -z "${BUNDLE_EXEC}" ]; then
        BUNDLE_EXEC="${APP_NAME}"
    fi
    sed -e "s|\${MACOSX_BUNDLE_EXECUTABLE_NAME}|${BUNDLE_EXEC}|g" \
        -e "s|\${PROJECT_VERSION}|${VERSION}|g" \
        "${SWMCU_REPO_ROOT}/packaging/macos/Info.plist.in" > "${PLIST}"
    plutil -lint "${PLIST}" >/dev/null || swmcu_die "generated Info.plist failed plutil validation"
    BUNDLE_ID="$(plist_value CFBundleIdentifier)"
    swmcu_log "Info.plist rendered from packaging/macos/Info.plist.in"
fi

[ -x "${EXECUTABLE}" ] || swmcu_die "missing executable: ${EXECUTABLE}"
swmcu_log "bundle id: ${BUNDLE_ID}; executable: ${EXECUTABLE}"

if [ "${BUNDLE_ID}" != "${APP_ID}" ]; then
    swmcu_warn "bundle id is '${BUNDLE_ID}' but SWMCU_APP_ID is '${APP_ID}' (set SWMCU_APP_ID to match)"
fi

# ---------------------------------------------------------------------------
# 4. Deploy Qt frameworks and plugins with macdeployqt
# ---------------------------------------------------------------------------
MACDEPLOYQT=""
for candidate in \
    "${QT_PREFIX}/bin/macdeployqt6" \
    "${QT_PREFIX}/bin/macdeployqt" \
    "${QT_PREFIX}/bin/macdeployqt6.app/Contents/MacOS/macdeployqt6"; do
    if [ -x "${candidate}" ]; then
        MACDEPLOYQT="${candidate}"
        break
    fi
done
if [ -z "${MACDEPLOYQT}" ] && command -v macdeployqt6 >/dev/null 2>&1; then
    MACDEPLOYQT="$(command -v macdeployqt6)"
elif [ -z "${MACDEPLOYQT}" ] && command -v macdeployqt >/dev/null 2>&1; then
    MACDEPLOYQT="$(command -v macdeployqt)"
fi
[ -n "${MACDEPLOYQT}" ] || swmcu_die "macdeployqt not found under ${QT_PREFIX}/bin or on PATH"

DEPLOY_ARGS=(-always-overwrite "-verbose=1")
if [ -d "${SWMCU_REPO_ROOT}/qml" ]; then
    DEPLOY_ARGS+=("-qmldir=${SWMCU_REPO_ROOT}/qml")
fi
if [ "${SWMCU_APPSTORE_COMPLIANT:-0}" = "1" ]; then
    DEPLOY_ARGS+=(-appstore-compliant)
fi

if [ "${SKIP_CODESIGN}" -eq 1 ]; then
    DEPLOY_ARGS+=(-no-codesign)
else
    if [ -n "${IDENTITY}" ] && [ "${IDENTITY}" != "-" ]; then
        DEPLOY_ARGS+=("-codesign=${IDENTITY}")
    fi
    if [ "${SWMCU_HARDENED_RUNTIME:-0}" = "1" ] || [ -n "${IDENTITY}" ] || [ -n "${SWMCU_NOTARY_PROFILE:-}" ]; then
        DEPLOY_ARGS+=(-hardened-runtime)
    fi
    if [ "${SWMCU_CODESIGN_TIMESTAMP:-0}" = "1" ] || [ -n "${SWMCU_NOTARY_PROFILE:-}" ]; then
        DEPLOY_ARGS+=(-timestamp)
    fi
fi

swmcu_run "${MACDEPLOYQT}" "${APP_PATH}" "${DEPLOY_ARGS[@]}"

# Sign the outer bundle explicitly. Some Qt installations ship the executable
# linker-signed only, and macdeployqt does not always add the bundle signature
# and sealed resources, which makes `codesign --verify --deep --strict` fail.
# Re-signing here covers both ad-hoc local builds and Developer ID builds, and
# applies optional hardened-runtime flags and entitlements to the bundle.
if [ "${SKIP_CODESIGN}" -ne 1 ]; then
    SIGN_ARGS=(--force --deep --sign)
    if [ -n "${IDENTITY}" ]; then
        SIGN_ARGS+=("${IDENTITY}")
        if [ "${SWMCU_HARDENED_RUNTIME:-0}" = "1" ] || [ -n "${SWMCU_NOTARY_PROFILE:-}" ]; then
            SIGN_ARGS+=(--options runtime)
        fi
        if [ "${SWMCU_CODESIGN_TIMESTAMP:-0}" = "1" ] || [ -n "${SWMCU_NOTARY_PROFILE:-}" ]; then
            SIGN_ARGS+=(--timestamp)
        fi
        if [ -n "${SWMCU_ENTITLEMENTS:-}" ]; then
            [ -f "${SWMCU_ENTITLEMENTS}" ] || swmcu_die "SWMCU_ENTITLEMENTS does not exist: ${SWMCU_ENTITLEMENTS}"
            SIGN_ARGS+=(--entitlements "${SWMCU_ENTITLEMENTS}")
        fi
    else
        SIGN_ARGS+=(-)
    fi
    swmcu_log "signing application bundle (${IDENTITY:-ad-hoc})"
    swmcu_run codesign "${SIGN_ARGS[@]}" "${APP_PATH}"
fi

if [ "${SKIP_CODESIGN}" -ne 1 ]; then
    swmcu_log "verifying code signature"
    if ! codesign --verify --deep --strict --verbose=2 "${APP_PATH}"; then
        swmcu_die "codesign verification failed for ${APP_PATH}"
    fi
else
    swmcu_log "skipping code signature verification (--no-sign)"
fi

# ---------------------------------------------------------------------------
# 5. Package as DMG and/or ZIP
# ---------------------------------------------------------------------------
ARTIFACT_BASE="swmcu-${VERSION}-macos-${ARCH}"
DMG="${DIST_DIR}/${ARTIFACT_BASE}.dmg"
ZIP="${DIST_DIR}/${ARTIFACT_BASE}.zip"
STAGE_DIR="${DIST_DIR}/.dmg-stage-$$"
cleanup() {
    rm -rf "${STAGE_DIR}"
}
trap cleanup EXIT

make_zip() {
    rm -f "${ZIP}"
    if command -v ditto >/dev/null 2>&1; then
        ditto -c -k --keepParent "${APP_PATH}" "${ZIP}"
    else
        (cd "$(dirname "${APP_PATH}")" && zip -qry "${ZIP}" "$(basename "${APP_PATH}")")
    fi
    swmcu_log "created ${ZIP}"
}

make_dmg() {
    swmcu_require_cmd hdiutil "macOS disk image tool"
    rm -rf "${STAGE_DIR}" "${DMG}"
    mkdir -p "${STAGE_DIR}"
    ditto "${APP_PATH}" "${STAGE_DIR}/$(basename "${APP_PATH}")"
    ln -s /Applications "${STAGE_DIR}/Applications"
    if [ -f "${SWMCU_REPO_ROOT}/LICENSE" ]; then
        cp -f "${SWMCU_REPO_ROOT}/LICENSE" "${STAGE_DIR}/LICENSE"
    fi
    if ! hdiutil create -volname "swmcu ${VERSION}" -srcfolder "${STAGE_DIR}" -ov -format UDZO "${DMG}" >/dev/null; then
        # Newer macOS releases deprecate `hdiutil create` in favour of
        # `diskutil image create from`; fall back to it when available.
        swmcu_warn "hdiutil create failed; retrying with diskutil image create"
        swmcu_require_cmd diskutil "macOS disk utility"
        rm -f "${DMG}"
        diskutil image create from "${STAGE_DIR}" --volumeName "swmcu ${VERSION}" --format UDZO "${DMG}" >/dev/null
    fi
    swmcu_log "created ${DMG}"

    if [ -n "${SWMCU_NOTARY_PROFILE:-}" ]; then
        swmcu_require_cmd xcrun "Xcode command line tools"
        swmcu_run xcrun notarytool submit "${DMG}" --keychain-profile "${SWMCU_NOTARY_PROFILE}" --wait
        swmcu_run xcrun stapler staple "${DMG}"
        swmcu_run xcrun stapler validate "${DMG}"
    fi
}

MADE_ANY=0
case "${FORMAT}" in
    zip)
        make_zip
        MADE_ANY=1
        ;;
    dmg)
        if command -v hdiutil >/dev/null 2>&1; then
            make_dmg
        else
            swmcu_warn "hdiutil not available; falling back to zip"
            make_zip
        fi
        MADE_ANY=1
        ;;
    both)
        make_zip
        if command -v hdiutil >/dev/null 2>&1; then
            make_dmg
        else
            swmcu_warn "hdiutil not available; skipping DMG"
        fi
        MADE_ANY=1
        ;;
esac

if [ "${MADE_ANY}" -ne 1 ]; then
    swmcu_die "no artifact was produced"
fi

swmcu_log "done. Artifacts in ${DIST_DIR}:"
ls -lh "${DIST_DIR}"/swmcu-"${VERSION}"-macos-"${ARCH}".* 2>/dev/null || true
