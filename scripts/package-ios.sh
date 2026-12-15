#!/usr/bin/env bash
# Build and package swmcu for iOS and iPadOS (Qt 6.8+ for iOS).
#
# Modes (default: device):
#   device (signed)   xcodebuild archive + -exportArchive -> swmcu-<version>-ios-arm64.ipa
#   device (unsigned) xcodebuild build with signing disabled -> ...-ios-arm64-unsigned.zip
#                     and ...-ios-arm64-unsigned.ipa (Payload/swmcu.app; not
#                     installable without signing/provisioning)
#   --simulator       xcodebuild build for iOS Simulator -> ...-ios-simulator-<arch>.zip
#
# Artifacts (default: <repo>/dist):
#   swmcu-<version>-ios-arm64.ipa
#   swmcu-<version>-ios-arm64-unsigned.zip
#   swmcu-<version>-ios-simulator-<arch>.zip
#
# Environment:
#   QT_IOS_PATH            Qt for iOS kit prefix (e.g. <Qt>/6.8.3/ios)
#   QT_HOST_PATH           Host Qt prefix (default: sibling "macos" kit next to QT_IOS_PATH)
#   TEAM_ID                Apple development team id; empty means unsigned device build
#   CODESIGN_IDENTITY      Optional signing identity (e.g. "Apple Development" / "Apple Distribution")
#   SWMCU_IOS_SIGNING_STYLE   Automatic (default) or Manual
#   SWMCU_IOS_PROVISIONING_PROFILE  Provisioning profile name/UUID for Manual signing
#   SWMCU_IOS_EXPORT_METHOD   development (default), ad-hoc, app-store-connect, release-testing
#   SWMCU_VERSION          Override the version from CMakeLists.txt
#   SWMCU_BUILD_DIR        Build directory (default: <repo>/build-ios)
#   SWMCU_DIST_DIR         Output directory (default: <repo>/dist)
#   SWMCU_ENABLE_3D        ON/OFF (default: ON)
#   SWMCU_IOS_DEPLOYMENT_TARGET  Minimum iOS version used when compiling assets (default: 16.0)
#   SWMCU_IOS_GENERATOR    Xcode (default) or Ninja. Ninja builds the simulator and
#                          unsigned device bundles without generating an Xcode
#                          project, which is useful in headless/CI environments;
#                          signed device archives still require the Xcode generator.
#   SWMCU_IOS_SIM_ARCH     Simulator architecture (default: host arch). Use x86_64
#                          with Qt kits that only ship an x86_64 simulator slice
#                          (for example Qt 6.8.0).
#
# This script only runs on macOS with Xcode and the Xcode command line tools.

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=../packaging/common/common.sh
. "${SCRIPT_DIR}/../packaging/common/common.sh"

usage() {
    cat <<EOF
Usage: $(basename "$0") [options]

Build swmcu for iOS/iPadOS and create an .ipa (signed device build) or .zip.

Options:
  --simulator             Build for the iOS Simulator instead of a device
  --unsigned              Force an unsigned device build (same as leaving TEAM_ID empty)
  --team-id ID            Apple development team id (default: \$TEAM_ID)
  --identity NAME         Codesign identity (default: \$CODESIGN_IDENTITY)
  --export-method METHOD  development (default), ad-hoc, app-store-connect, release-testing
  --archive PATH          Export an existing .xcarchive instead of building
  --ninja                 Build with Ninja instead of Xcode (simulator/unsigned)
  --build-dir DIR         Build directory (default: \$SWMCU_BUILD_DIR or <repo>/build-ios)
  --dist-dir DIR          Output directory (default: \$SWMCU_DIST_DIR or <repo>/dist)
  --version VER           Override the version read from CMakeLists.txt
  --reconfigure           Force CMake to re-run configuration
  --keep-xcarchive        Copy the .xcarchive into the dist directory
  -h, --help              Show this help

Environment: QT_IOS_PATH, QT_HOST_PATH, TEAM_ID, CODESIGN_IDENTITY,
SWMCU_IOS_SIGNING_STYLE, SWMCU_IOS_PROVISIONING_PROFILE, SWMCU_IOS_EXPORT_METHOD,
SWMCU_VERSION, SWMCU_BUILD_DIR, SWMCU_DIST_DIR, SWMCU_ENABLE_3D,
SWMCU_IOS_DEPLOYMENT_TARGET.
SWMCU_IOS_GENERATOR, SWMCU_IOS_SIM_ARCH.
EOF
}

BUILD_DIR="${SWMCU_BUILD_DIR:-${SWMCU_REPO_ROOT}/build-ios}"
DIST_DIR="$(swmcu_dist_dir)"
VERSION="$(swmcu_version)"
APP_ID="$(swmcu_app_id)"
SCHEME="swmcu"
MODE="device"
UNSIGNED=0
TEAM_ID="${TEAM_ID:-}"
IDENTITY="${CODESIGN_IDENTITY:-}"
SIGNING_STYLE="${SWMCU_IOS_SIGNING_STYLE:-Automatic}"
PROFILE="${SWMCU_IOS_PROVISIONING_PROFILE:-}"
EXPORT_METHOD="${SWMCU_IOS_EXPORT_METHOD:-development}"
DEPLOY_MIN="${SWMCU_IOS_DEPLOYMENT_TARGET:-16.0}"
EXISTING_ARCHIVE=""
RECONFIGURE=0
KEEP_XCARCHIVE=0
GENERATOR="${SWMCU_IOS_GENERATOR:-Xcode}"

while [ "$#" -gt 0 ]; do
    case "$1" in
        --simulator) MODE="simulator"; shift ;;
        --unsigned) UNSIGNED=1; shift ;;
        --team-id) TEAM_ID="$2"; shift 2 ;;
        --identity) IDENTITY="$2"; shift 2 ;;
        --export-method) EXPORT_METHOD="$2"; shift 2 ;;
        --archive) EXISTING_ARCHIVE="$2"; shift 2 ;;
        --build-dir) BUILD_DIR="$2"; shift 2 ;;
        --dist-dir) DIST_DIR="$2"; shift 2 ;;
        --version) VERSION="$2"; shift 2 ;;
        --reconfigure) RECONFIGURE=1; shift ;;
        --keep-xcarchive) KEEP_XCARCHIVE=1; shift ;;
        --ninja) GENERATOR="Ninja"; shift ;;
        -h|--help) usage; exit 0 ;;
        *) swmcu_die "unknown option: $1 (try --help)" ;;
    esac
done

case "${EXPORT_METHOD}" in
    development|ad-hoc|app-store-connect|release-testing) ;;
    *) swmcu_die "unsupported export method '${EXPORT_METHOD}' (expected development, ad-hoc, app-store-connect or release-testing)" ;;
esac
case "${SIGNING_STYLE}" in
    Automatic|Manual) ;;
    *) swmcu_die "SWMCU_IOS_SIGNING_STYLE must be Automatic or Manual (got: ${SIGNING_STYLE})" ;;
esac
case "${GENERATOR}" in
    Xcode|Ninja) ;;
    *) swmcu_die "SWMCU_IOS_GENERATOR must be Xcode or Ninja (got: ${GENERATOR})" ;;
esac
if [ "${GENERATOR}" = "Ninja" ] && [ "${MODE}" = "device" ] && [ "${UNSIGNED}" -ne 1 ] && [ -n "${TEAM_ID}" ]; then
    swmcu_die "signed device archives need the Xcode generator; rerun without --ninja"
fi

if [ "$(uname -s)" != "Darwin" ]; then
    swmcu_die "iOS packaging must run on macOS; current host: $(uname -s)"
fi
swmcu_require_cmd xcodebuild "install Xcode"
swmcu_require_cmd xcrun "install Xcode command line tools"
swmcu_require_cmd plutil "macOS system tool"

# --- Qt kits ---------------------------------------------------------------
QT_IOS_PATH="$(swmcu_qt_prefix QT_IOS_PATH "Qt for iOS" 0)"
QT_CMAKE="${QT_IOS_PATH}/bin/qt-cmake"
[ -x "${QT_CMAKE}" ] || swmcu_die "qt-cmake not found in Qt for iOS kit: ${QT_CMAKE}"

if [ -z "${QT_HOST_PATH:-}" ]; then
    SIBLING_HOST_QT="$(dirname "${QT_IOS_PATH}")/macos"
    if [ -d "${SIBLING_HOST_QT}" ]; then
        QT_HOST_PATH="${SIBLING_HOST_QT}"
    else
        swmcu_warn "QT_HOST_PATH is not set and no sibling macos kit was found; Qt may refuse to configure the cross build"
    fi
fi
if [ -n "${QT_HOST_PATH:-}" ] && [ ! -d "${QT_HOST_PATH}" ]; then
    swmcu_die "QT_HOST_PATH does not exist: ${QT_HOST_PATH}"
fi
swmcu_log "Qt for iOS kit: ${QT_IOS_PATH}"
if [ -n "${QT_HOST_PATH:-}" ]; then
    swmcu_log "host Qt: ${QT_HOST_PATH}"
fi
swmcu_log "version: ${VERSION}; mode: ${MODE}; export method: ${EXPORT_METHOD}"

mkdir -p "${DIST_DIR}"
WORK_DIR="${DIST_DIR}/.swmcu-ios-work-$$"
cleanup() {
    if [ "${SWMCU_KEEP_STAGE:-0}" = "1" ]; then
        swmcu_log "keeping work directory: ${WORK_DIR}"
    else
        rm -rf "${WORK_DIR}"
    fi
}
trap cleanup EXIT
mkdir -p "${WORK_DIR}"

# --- Helpers ---------------------------------------------------------------
# Compile packaging/ios/Assets.xcassets into the app if the Xcode build did not
# already produce Assets.car (for example when the catalog is not wired into
# the CMake target). Generated icons are compiled into a temporary copy.
ensure_ios_icons() {
    local app="$1"
    local platform="$2"
    local resign_mode="$3" # adhoc | none | archive

    if [ -f "${app}/Assets.car" ]; then
        swmcu_log "asset catalog already compiled into $(basename "${app}")"
        return 0
    fi

    local assets_dir="${SWMCU_REPO_ROOT}/packaging/ios/Assets.xcassets"
    local icon="${assets_dir}/AppIcon.appiconset/AppIcon-1024.png"
    if [ ! -f "${icon}" ]; then
        local src1024="${SWMCU_REPO_ROOT}/resources/icons/swmcu-1024.png"
        local src512="${SWMCU_REPO_ROOT}/resources/icons/swmcu-512.png"
        local tmp_assets="${WORK_DIR}/Assets.xcassets"
        rm -rf "${tmp_assets}"
        cp -R "${assets_dir}" "${tmp_assets}"
        if [ -f "${src1024}" ]; then
            sips -s format png "${src1024}" --out "${tmp_assets}/AppIcon.appiconset/AppIcon-1024.png" >/dev/null 2>&1 \
                || cp -f "${src1024}" "${tmp_assets}/AppIcon.appiconset/AppIcon-1024.png"
            swmcu_log "using resources/icons/swmcu-1024.png for the iOS app icon"
        elif [ -f "${src512}" ]; then
            swmcu_warn "resources/icons/swmcu-1024.png not found; upscaling swmcu-512.png for the iOS app icon"
            sips -z 1024 1024 -s format png "${src512}" --out "${tmp_assets}/AppIcon.appiconset/AppIcon-1024.png" >/dev/null 2>&1 \
                || swmcu_die "failed to generate AppIcon-1024.png from ${src512}"
        else
            swmcu_warn "no iOS icon source found (resources/icons/swmcu-1024.png or swmcu-512.png); skipping asset catalog compilation"
            return 0
        fi
        assets_dir="${tmp_assets}"
    fi

    local partial="${WORK_DIR}/Assets-partial-${platform}.plist"
    swmcu_log "compiling iOS asset catalog with actool"
    swmcu_run xcrun actool --compile "${app}" \
        --platform "${platform}" \
        --minimum-deployment-target "${DEPLOY_MIN}" \
        --app-icon AppIcon \
        --output-partial-info-plist "${partial}" \
        --target-device iphone --target-device ipad \
        --output-format human-readable-text --notices --warnings --errors \
        "${assets_dir}"

    if [ ! -f "${partial}" ]; then
        swmcu_warn "actool did not produce a partial Info.plist; continuing without icon metadata"
        return 0
    fi

    local plist="${app}/Info.plist"
    swmcu_log "merging asset catalog metadata into Info.plist"
    if command -v python3 >/dev/null 2>&1; then
        python3 - "${plist}" "${partial}" <<'PY'
import plistlib
import sys

info_path, partial_path = sys.argv[1], sys.argv[2]
with open(info_path, "rb") as handle:
    info = plistlib.load(handle)
with open(partial_path, "rb") as handle:
    extra = plistlib.load(handle)
info.update(extra)
with open(info_path, "wb") as handle:
    plistlib.dump(info, handle, fmt=plistlib.FMT_BINARY)
PY
    else
        /usr/libexec/PlistBuddy -c "Merge ${partial}" "${plist}" >/dev/null
    fi
    plutil -lint "${plist}" >/dev/null || swmcu_die "Info.plist validation failed after merging asset catalog metadata"

    case "${resign_mode}" in
        adhoc)
            swmcu_log "ad-hoc signing $(basename "${app}") after asset catalog update"
            swmcu_run codesign --force --sign - "${app}"
            ;;
        none)
            swmcu_log "unsigned build; skipping codesign after asset catalog update"
            ;;
        archive)
            swmcu_log "asset catalog added to the archived app; xcodebuild -exportArchive re-signs it"
            ;;
    esac
}

print_app_info() {
    local app="$1"
    local plist="${app}/Info.plist"
    plutil -lint "${plist}" >/dev/null || swmcu_die "Info.plist validation failed: ${plist}"
    swmcu_log "bundle id: $(plutil -extract CFBundleIdentifier raw -o - "${plist}" 2>/dev/null || echo unknown); version: $(plutil -extract CFBundleShortVersionString raw -o - "${plist}" 2>/dev/null || echo unknown)"
}

find_app() {
    local derived="$1"
    local config_dir="$2"
    local candidate
    for candidate in \
        "${derived}/Build/Products/${config_dir}/swmcu.app" \
        "${derived}/Build/Products/${config_dir}/Release/swmcu.app"; do
        if [ -d "${candidate}" ]; then
            printf '%s\n' "${candidate}"
            return 0
        fi
    done
    return 1
}

zip_app() {
    local app="$1"
    local out="$2"
    rm -f "${out}"
    if command -v ditto >/dev/null 2>&1; then
        ditto -c -k --keepParent "${app}" "${out}"
    else
        (cd "$(dirname "${app}")" && zip -qry "${out}" "$(basename "${app}")")
    fi
    swmcu_log "created ${out}"
}

ipa_app() {
    local app="$1"
    local out="$2"
    local stage="${WORK_DIR}/Payload"
    rm -rf "${stage}"
    mkdir -p "${stage}"
    cp -R "${app}" "${stage}/swmcu.app"
    rm -f "${out}"
    if command -v ditto >/dev/null 2>&1; then
        (cd "${WORK_DIR}" && ditto -c -k --keepParent Payload "${out}")
    else
        (cd "${WORK_DIR}" && zip -qry "${out}" Payload)
    fi
    swmcu_log "created ${out}"
}

# Xcode adds platform metadata to Info.plist during the build. A CMake Ninja
# build produces the bundle directly, so add the keys iOS needs to install and
# launch the app, before signing.
inject_ios_platform_metadata() {
    local app="$1"
    local sdk="$2"
    local plist="${app}/Info.plist"
    [ -f "${plist}" ] || swmcu_die "Info.plist not found in ${app}"
    local sdk_version
    sdk_version="$(xcrun --sdk "${sdk}" --show-sdk-version 2>/dev/null || true)"
    local platform_name="iphoneos"
    local bundle_platform="iPhoneOS"
    if [ "${sdk}" = "iphonesimulator" ]; then
        platform_name="iphonesimulator"
        bundle_platform="iPhoneSimulator"
    fi
    swmcu_log "adding ${platform_name} platform metadata to Info.plist"
    if command -v python3 >/dev/null 2>&1; then
        python3 - "${plist}" "${DEPLOY_MIN}" "${platform_name}" "${bundle_platform}" "${sdk_version}" <<'PY'
import plistlib
import sys

info_path, deploy_min, platform_name, bundle_platform, sdk_version = sys.argv[1:6]
with open(info_path, "rb") as handle:
    info = plistlib.load(handle)
info.setdefault("MinimumOSVersion", deploy_min)
info.setdefault("UIDeviceFamily", [1, 2])
info["CFBundleSupportedPlatforms"] = [bundle_platform]
info["DTPlatformName"] = platform_name
info.setdefault("DTCompiler", "com.apple.compilers.llvm.clang.1_0")
if sdk_version:
    info["DTSDKName"] = f"{platform_name}{sdk_version}"
    info["DTPlatformVersion"] = sdk_version
with open(info_path, "wb") as handle:
    plistlib.dump(info, handle, fmt=plistlib.FMT_BINARY)
PY
    else
        swmcu_warn "python3 not found; skipping iOS platform metadata injection"
    fi
    plutil -lint "${plist}" >/dev/null || swmcu_die "Info.plist validation failed after platform metadata update"
}

# --- Export an existing archive (or one built below) ----------------------
export_archive() {
    local archive="$1"
    [ -d "${archive}" ] || swmcu_die "xcarchive not found: ${archive}"
    local archived_app="${archive}/Products/Applications/swmcu.app"
    if [ -d "${archived_app}" ]; then
        ensure_ios_icons "${archived_app}" "iphoneos" "archive"
        print_app_info "${archived_app}"
    fi

    local export_dir="${WORK_DIR}/export"
    local export_options="${WORK_DIR}/ExportOptions.plist"
    mkdir -p "${export_dir}"
    sed -e "s|@EXPORT_METHOD@|${EXPORT_METHOD}|g" \
        -e "s|@TEAM_ID@|${TEAM_ID}|g" \
        -e "s|@SIGNING_STYLE@|${SIGNING_STYLE}|g" \
        -e "s|@SIGNING_CERTIFICATE@|${IDENTITY}|g" \
        "${SWMCU_REPO_ROOT}/packaging/ios/ExportOptions.plist.in" > "${export_options}"
    if [ -z "${IDENTITY}" ]; then
        plutil -remove signingCertificate "${export_options}" >/dev/null
    fi
    if [ -n "${PROFILE}" ]; then
        /usr/libexec/PlistBuddy -c "Add :provisioningProfiles dict" \
            -c "Add :provisioningProfiles:${APP_ID} string ${PROFILE}" "${export_options}" >/dev/null
    fi
    plutil -lint "${export_options}" >/dev/null || swmcu_die "generated ExportOptions.plist failed validation"

    local export_args=(
        -exportArchive
        -archivePath "${archive}"
        -exportOptionsPlist "${export_options}"
        -exportPath "${export_dir}"
    )
    if [ "${SIGNING_STYLE}" = "Automatic" ]; then
        export_args+=(-allowProvisioningUpdates)
    fi
    swmcu_run xcodebuild "${export_args[@]}"

    local ipa
    ipa="$(find "${export_dir}" -maxdepth 1 -name '*.ipa' -type f | head -n 1 || true)"
    if [ -z "${ipa}" ]; then
        swmcu_warn "no .ipa produced; contents of ${export_dir}:"
        ls -la "${export_dir}" >&2 || true
        swmcu_die "xcodebuild -exportArchive did not produce an .ipa (check signing, team id and export method)"
    fi
    local out="${DIST_DIR}/swmcu-${VERSION}-ios-arm64.ipa"
    cp -f "${ipa}" "${out}"
    swmcu_log "created ${out}"

    if [ "${KEEP_XCARCHIVE}" -eq 1 ]; then
        local keep="${DIST_DIR}/swmcu-${VERSION}-ios.xcarchive"
        rm -rf "${keep}"
        cp -R "${archive}" "${keep}"
        swmcu_log "kept xcarchive at ${keep}"
    fi
}

if [ -n "${EXISTING_ARCHIVE}" ]; then
    [ "${MODE}" = "device" ] || swmcu_die "--archive cannot be combined with --simulator"
    export_archive "${EXISTING_ARCHIVE}"
    exit 0
fi

# --- Configure -------------------------------------------------------------
if [ "$MODE" = "simulator" ]; then
    SDK="iphonesimulator"
    DESTINATION="generic/platform=iOS Simulator"
    CONFIG_DIR="Release-iphonesimulator"
else
    SDK="iphoneos"
    DESTINATION="generic/platform=iOS"
    CONFIG_DIR="Release-iphoneos"
fi
PROJECT="${BUILD_DIR}/swmcu.xcodeproj"
ARCHIVE_PATH="${WORK_DIR}/swmcu-${VERSION}-ios.xcarchive"

if [ "${RECONFIGURE}" -eq 1 ] || [ ! -f "${BUILD_DIR}/CMakeCache.txt" ]; then
    mkdir -p "${BUILD_DIR}"
    CONFIGURE_ARGS=(
        -S "${SWMCU_REPO_ROOT}"
        -B "${BUILD_DIR}"
        -DCMAKE_BUILD_TYPE=Release
        -DQT_APPLE_SDK="${SDK}"
        -DCMAKE_OSX_SYSROOT="${SDK}"
        -DSWMCU_ENABLE_3D="${SWMCU_ENABLE_3D:-ON}"
        -DSWMCU_BUILD_TESTS=OFF
    )
    if [ "${GENERATOR}" = "Ninja" ]; then
        swmcu_require_cmd cmake "install CMake"
        CONFIGURE_ARGS+=(-G Ninja)
    else
        CONFIGURE_ARGS+=(-G Xcode)
    fi
    if [ "$MODE" = "simulator" ]; then
        SIM_ARCH="${SWMCU_IOS_SIM_ARCH:-$(uname -m)}"
        case "${SIM_ARCH}" in
            arm64|x86_64) ;;
            *) swmcu_die "SWMCU_IOS_SIM_ARCH must be arm64 or x86_64 (got: ${SIM_ARCH})" ;;
        esac
        CONFIGURE_ARGS+=("-DCMAKE_OSX_ARCHITECTURES=${SIM_ARCH}")
    else
        CONFIGURE_ARGS+=("-DCMAKE_OSX_ARCHITECTURES=arm64")
    fi
    if [ -n "${QT_HOST_PATH:-}" ]; then
        CONFIGURE_ARGS+=("-DQT_HOST_PATH=${QT_HOST_PATH}")
    fi
    swmcu_run "${QT_CMAKE}" "${CONFIGURE_ARGS[@]}"
else
    swmcu_log "reusing existing Xcode project in ${BUILD_DIR}"
fi
if [ "${GENERATOR}" = "Xcode" ]; then
    [ -d "${PROJECT}" ] || swmcu_die "Xcode project not found: ${PROJECT}"
fi

# --- Simulator build -------------------------------------------------------
if [ "$MODE" = "simulator" ]; then
    if [ "${GENERATOR}" = "Ninja" ]; then
        swmcu_log "building simulator app with Ninja"
        swmcu_run cmake --build "${BUILD_DIR}" --config Release --parallel
        APP="${BUILD_DIR}/swmcu.app"
        [ -d "${APP}" ] || swmcu_die "could not find swmcu.app in ${BUILD_DIR}"
        inject_ios_platform_metadata "${APP}" "iphonesimulator"
        ensure_ios_icons "${APP}" "iphonesimulator" "adhoc"
        print_app_info "${APP}"
        SIM_ARCH_ACTUAL="$(lipo -archs "${APP}/swmcu" 2>/dev/null | tr ' ' '-' || true)"
        [ -n "${SIM_ARCH_ACTUAL}" ] || SIM_ARCH_ACTUAL="${SIM_ARCH:-$(uname -m)}"
        OUT="${DIST_DIR}/swmcu-${VERSION}-ios-simulator-${SIM_ARCH_ACTUAL}.zip"
        zip_app "${APP}" "${OUT}"
        swmcu_log "done. Artifact: ${OUT}"
        exit 0
    fi
    DERIVED="${WORK_DIR}/DerivedData"
    swmcu_run xcodebuild build \
        -project "${PROJECT}" \
        -scheme "${SCHEME}" \
        -configuration Release \
        -sdk iphonesimulator \
        -destination "${DESTINATION}" \
        -derivedDataPath "${DERIVED}"
    APP="$(find_app "${DERIVED}" "${CONFIG_DIR}")" || swmcu_die "could not find swmcu.app in ${DERIVED}/Build/Products/${CONFIG_DIR}"
    ensure_ios_icons "${APP}" "iphonesimulator" "adhoc"
    print_app_info "${APP}"
    SIM_ARCH="$(lipo -archs "${APP}/swmcu" 2>/dev/null | tr ' ' '-' || true)"
    [ -n "${SIM_ARCH}" ] || SIM_ARCH="x86_64"
    OUT="${DIST_DIR}/swmcu-${VERSION}-ios-simulator-${SIM_ARCH}.zip"
    zip_app "${APP}" "${OUT}"
    swmcu_log "done. Artifact: ${OUT}"
    swmcu_log "note: Qt 6.8.0 simulator libraries are x86_64 (Rosetta); Qt 6.8.3+ ships arm64 simulator slices."
    exit 0
fi

# --- Device unsigned build -------------------------------------------------
if [ "${UNSIGNED}" -eq 1 ] || [ -z "${TEAM_ID}" ]; then
    if [ "${UNSIGNED}" -ne 1 ]; then
        swmcu_warn "TEAM_ID is not set; producing an unsigned device build (not installable without signing)"
    fi
    if [ "${GENERATOR}" = "Ninja" ]; then
        swmcu_log "building unsigned device app with Ninja"
        swmcu_run cmake --build "${BUILD_DIR}" --config Release --parallel
        APP="${BUILD_DIR}/swmcu.app"
        [ -d "${APP}" ] || swmcu_die "could not find swmcu.app in ${BUILD_DIR}"
        inject_ios_platform_metadata "${APP}" "iphoneos"
        ensure_ios_icons "${APP}" "iphoneos" "none"
        print_app_info "${APP}"
        OUT="${DIST_DIR}/swmcu-${VERSION}-ios-arm64-unsigned.zip"
        zip_app "${APP}" "${OUT}"
        OUT_IPA="${DIST_DIR}/swmcu-${VERSION}-ios-arm64-unsigned.ipa"
        ipa_app "${APP}" "${OUT_IPA}"
        swmcu_log "done. Artifact: ${OUT}"
        swmcu_log "      Artifact: ${OUT_IPA}"
        swmcu_log "This bundle is unsigned; sign it with a development or distribution identity before installing on a device."
        exit 0
    fi
    DERIVED="${WORK_DIR}/DerivedData"
    swmcu_run xcodebuild build \
        -project "${PROJECT}" \
        -scheme "${SCHEME}" \
        -configuration Release \
        -sdk iphoneos \
        -destination "${DESTINATION}" \
        -derivedDataPath "${DERIVED}" \
        CODE_SIGNING_ALLOWED=NO \
        CODE_SIGNING_REQUIRED=NO \
        CODE_SIGN_IDENTITY=""
    APP="$(find_app "${DERIVED}" "${CONFIG_DIR}")" || swmcu_die "could not find swmcu.app in ${DERIVED}/Build/Products/${CONFIG_DIR}"
    ensure_ios_icons "${APP}" "iphoneos" "none"
    print_app_info "${APP}"
    OUT="${DIST_DIR}/swmcu-${VERSION}-ios-arm64-unsigned.zip"
    zip_app "${APP}" "${OUT}"
    OUT_IPA="${DIST_DIR}/swmcu-${VERSION}-ios-arm64-unsigned.ipa"
    ipa_app "${APP}" "${OUT_IPA}"
    swmcu_log "done. Artifact: ${OUT}"
    swmcu_log "      Artifact: ${OUT_IPA}"
    swmcu_log "This bundle is unsigned; sign it with a development or distribution identity before installing on a device."
    exit 0
fi

# --- Device signed build: archive + export IPA -----------------------------
ARCHIVE_ARGS=(
    archive
    -project "${PROJECT}"
    -scheme "${SCHEME}"
    -configuration Release
    -destination "${DESTINATION}"
    -archivePath "${ARCHIVE_PATH}"
)
if [ "${SIGNING_STYLE}" = "Automatic" ]; then
    ARCHIVE_ARGS+=(-allowProvisioningUpdates DEVELOPMENT_TEAM="${TEAM_ID}" CODE_SIGN_STYLE=Automatic)
else
    [ -n "${PROFILE}" ] || swmcu_die "manual signing requires SWMCU_IOS_PROVISIONING_PROFILE"
    ARCHIVE_ARGS+=(DEVELOPMENT_TEAM="${TEAM_ID}" CODE_SIGN_STYLE=Manual PROVISIONING_PROFILE_SPECIFIER="${PROFILE}")
fi
if [ -n "${IDENTITY}" ]; then
    ARCHIVE_ARGS+=(CODE_SIGN_IDENTITY="${IDENTITY}")
fi
swmcu_run xcodebuild "${ARCHIVE_ARGS[@]}"

[ -d "${ARCHIVE_PATH}" ] || swmcu_die "xcodebuild archive did not produce ${ARCHIVE_PATH}"
export_archive "${ARCHIVE_PATH}"
swmcu_log "done. Artifact: ${DIST_DIR}/swmcu-${VERSION}-ios-arm64.ipa"
