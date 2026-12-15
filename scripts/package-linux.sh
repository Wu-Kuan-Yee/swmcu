#!/usr/bin/env bash
# Build and package swmcu for Linux.
#
# Artifacts (default: <repo>/dist):
#   swmcu-<version>-linux-<arch>.tar.gz    staged /usr tree (requires a compatible Qt 6.8+ runtime)
#   swmcu-<version>-linux-<arch>.AppImage  self-contained bundle (when linuxdeploy + Qt plugin are available)
#   swmcu-<version>-linux-<arch>.deb       Debian package (when cpack + dpkg tools are available)
#   swmcu-<version>-linux-<arch>.rpm       RPM package (when cpack + rpmbuild are available)
#
# Environment:
#   QT_LINUX_PATH           Qt for Linux prefix (fallback: QT_ROOT_DIR, qtpaths6 on PATH)
#   SWMCU_VERSION           Override the version from CMakeLists.txt
#   SWMCU_BUILD_DIR         Build directory (default: <repo>/build)
#   SWMCU_DIST_DIR          Output directory (default: <repo>/dist)
#   SWMCU_ARCH              artifact architecture (default: host, normalized to x86_64/arm64/...)
#   SWMCU_ENABLE_3D         ON/OFF (default: ON)
#   SWMCU_LINUX_FORMATS     Comma-separated subset of: tar.gz,appimage,deb,rpm
#   LINUXDEPLOY             Path to linuxdeploy (default: from PATH)
#   LINUXDEPLOY_QT_PLUGIN   Path to linuxdeploy-plugin-qt (default: from PATH, or downloaded by linuxdeploy)
#   SWMCU_PACKAGE_CONTACT   Maintainer for DEB/RPM (default: swmcu maintainers <maintainers@swmcu.invalid>)
#   SWMCU_HOMEPAGE_URL      Optional homepage URL for package metadata
#   SWMCU_KEEP_STAGE        1 to keep the temporary staging directory
#
# This script must run on Linux.

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=../packaging/common/common.sh
. "${SCRIPT_DIR}/../packaging/common/common.sh"

usage() {
    cat <<EOF
Usage: $(basename "$0") [options]

Build swmcu and create Linux packages.

Options:
$(swmcu_print_common_options)
  --formats LIST      Comma-separated: tar.gz,appimage,deb,rpm
                      (default: \$SWMCU_LINUX_FORMATS or all four)

Environment: QT_LINUX_PATH (or QT_ROOT_DIR), SWMCU_VERSION, SWMCU_BUILD_DIR,
SWMCU_DIST_DIR, SWMCU_ARCH, SWMCU_ENABLE_3D, SWMCU_LINUX_FORMATS,
LINUXDEPLOY, LINUXDEPLOY_QT_PLUGIN, SWMCU_PACKAGE_CONTACT,
SWMCU_HOMEPAGE_URL, SWMCU_KEEP_STAGE.
EOF
}

BUILD_DIR="$(swmcu_build_dir)"
DIST_DIR="$(swmcu_dist_dir)"
VERSION="$(swmcu_version)"
ARCH="${SWMCU_ARCH:-$(swmcu_host_arch)}"
FORMATS="${SWMCU_LINUX_FORMATS:-tar.gz,appimage,deb,rpm}"
EXPLICIT_FORMATS=0
SKIP_BUILD=0
RECONFIGURE=0
PACKAGE_CONTACT="${SWMCU_PACKAGE_CONTACT:-swmcu maintainers <maintainers@swmcu.invalid>}"
HOMEPAGE_URL="${SWMCU_HOMEPAGE_URL:-https://swmcu.org}"

while [ "$#" -gt 0 ]; do
    case "$1" in
        --build-dir) BUILD_DIR="$2"; shift 2 ;;
        --dist-dir) DIST_DIR="$2"; shift 2 ;;
        --version) VERSION="$2"; shift 2 ;;
        --arch) ARCH="$2"; shift 2 ;;
        --formats) FORMATS="$2"; EXPLICIT_FORMATS=1; shift 2 ;;
        --skip-build) SKIP_BUILD=1; shift ;;
        --reconfigure) RECONFIGURE=1; shift ;;
        -h|--help) usage; exit 0 ;;
        *) swmcu_die "unknown option: $1 (try --help)" ;;
    esac
done

if [ "$(uname -s)" != "Linux" ]; then
    swmcu_die "Linux packaging must run on Linux; current host: $(uname -s)"
fi

# Validate requested formats.
IFS=',' read -r -a FORMAT_LIST <<< "${FORMATS}"
for format in "${FORMAT_LIST[@]}"; do
    case "${format}" in
        tar.gz|appimage|deb|rpm) ;;
        *) swmcu_die "unknown format '${format}' (expected tar.gz, appimage, deb, rpm)" ;;
    esac
done

format_requested() {
    local needle="$1" f
    for f in "${FORMAT_LIST[@]}"; do
        if [ "${f}" = "${needle}" ]; then return 0; fi
    done
    return 1
}

swmcu_require_cmd cmake "install CMake 3.21 or newer"
swmcu_require_cmd tar "GNU tar or bsdtar"
QT_PREFIX="$(swmcu_qt_prefix QT_LINUX_PATH "Qt for Linux")"
swmcu_log "Qt prefix: ${QT_PREFIX}"
swmcu_log "version: ${VERSION}; arch: ${ARCH}; formats: ${FORMATS}"

mkdir -p "${DIST_DIR}"

# ---------------------------------------------------------------------------
# 1. Build
# ---------------------------------------------------------------------------
if [ "${SKIP_BUILD}" -ne 1 ]; then
    mkdir -p "${BUILD_DIR}"
    if [ "${RECONFIGURE}" -eq 1 ] || [ ! -f "${BUILD_DIR}/CMakeCache.txt" ]; then
        GEN_ARGS=()
        if command -v ninja >/dev/null 2>&1; then
            GEN_ARGS=(-G Ninja)
        fi
        QT_CMAKE="${QT_PREFIX}/bin/qt-cmake"
        if [ -x "${QT_CMAKE}" ]; then
            swmcu_run "${QT_CMAKE}" -S "${SWMCU_REPO_ROOT}" -B "${BUILD_DIR}" ${GEN_ARGS[@]+"${GEN_ARGS[@]}"} \
                -DCMAKE_BUILD_TYPE=Release \
                -DCMAKE_INSTALL_PREFIX=/usr \
                -DSWMCU_ENABLE_3D="${SWMCU_ENABLE_3D:-ON}" \
                -DSWMCU_BUILD_TESTS="${SWMCU_PACKAGE_BUILD_TESTS:-OFF}"
        else
            swmcu_run cmake -S "${SWMCU_REPO_ROOT}" -B "${BUILD_DIR}" ${GEN_ARGS[@]+"${GEN_ARGS[@]}"} \
                -DCMAKE_BUILD_TYPE=Release \
                -DCMAKE_INSTALL_PREFIX=/usr \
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
# 2. Stage an FHS tree (usr/bin, usr/share/applications, icons, metainfo, docs)
# ---------------------------------------------------------------------------
WORK_DIR="${DIST_DIR}/.swmcu-linux-work-$$"
FHS_ROOT="${WORK_DIR}/fhs"
KEEP_STAGE="${SWMCU_KEEP_STAGE:-0}"
cleanup() {
    if [ "${KEEP_STAGE}" = "1" ]; then
        swmcu_log "keeping staging directory: ${FHS_ROOT}"
    else
        rm -rf "${WORK_DIR}"
    fi
}
trap cleanup EXIT
mkdir -p "${FHS_ROOT}/usr"

if ! cmake --install "${BUILD_DIR}" --prefix "${FHS_ROOT}/usr" >/dev/null 2>&1; then
    swmcu_warn "cmake --install reported an error or no install rules; falling back to the built executable"
fi

if [ ! -x "${FHS_ROOT}/usr/bin/swmcu" ]; then
    BUILT_BIN=""
    for candidate in \
        "${BUILD_DIR}/swmcu" \
        "${BUILD_DIR}/bin/swmcu" \
        "${BUILD_DIR}/Release/swmcu" \
        "${BUILD_DIR}/bin/Release/swmcu"; do
        if [ -x "${candidate}" ]; then
            BUILT_BIN="${candidate}"
            break
        fi
    done
    [ -n "${BUILT_BIN}" ] || swmcu_die "could not find the installed or built swmcu executable under ${BUILD_DIR}"
    mkdir -p "${FHS_ROOT}/usr/bin"
    install -m 0755 "${BUILT_BIN}" "${FHS_ROOT}/usr/bin/swmcu"
    swmcu_log "installed built executable to usr/bin/swmcu"
fi

# The CMake install rules place swmcu.desktop and a single 256 px swmcu.png
# icon; normalize them to the reverse-DNS desktop/icon ids used by the
# desktop entry, AppStream metadata and AppImage/Flatpak bundles.
rm -f "${FHS_ROOT}/usr/share/applications/swmcu.desktop" \
      "${FHS_ROOT}/usr/share/icons/hicolor/256x256/apps/swmcu.png"
install -Dm0644 "${SWMCU_REPO_ROOT}/packaging/linux/swmcu.desktop" \
    "${FHS_ROOT}/usr/share/applications/org.swmcu.swmcu.desktop"
install -Dm0644 "${SWMCU_REPO_ROOT}/packaging/linux/org.swmcu.swmcu.metainfo.xml" \
    "${FHS_ROOT}/usr/share/metainfo/org.swmcu.swmcu.metainfo.xml"
if [ -f "${SWMCU_REPO_ROOT}/LICENSE" ]; then
    install -Dm0644 "${SWMCU_REPO_ROOT}/LICENSE" "${FHS_ROOT}/usr/share/doc/swmcu/LICENSE"
fi

# Icons: install the project's pre-rendered PNG sizes into the hicolor theme,
# and an SVG source when available. A PNG (512 or 256 px) is required for the
# AppImage; extra sizes are generated from the SVG only when rsvg-convert is
# available and no pre-rendered PNG sizes exist.
ICON_SVG="${SWMCU_REPO_ROOT}/resources/icons/swmcu.svg"
ICON_PNG_FOR_APPIMAGE=""
ICON_SIZES=(16 24 32 48 64 128 256 512)
for size in "${ICON_SIZES[@]}"; do
    src_icon="${SWMCU_REPO_ROOT}/resources/icons/swmcu-${size}.png"
    if [ -f "${src_icon}" ]; then
        install -Dm0644 "${src_icon}" \
            "${FHS_ROOT}/usr/share/icons/hicolor/${size}x${size}/apps/org.swmcu.swmcu.png"
        if [ "${size}" = "512" ] || { [ "${size}" = "256" ] && [ -z "${ICON_PNG_FOR_APPIMAGE}" ]; }; then
            ICON_PNG_FOR_APPIMAGE="${FHS_ROOT}/usr/share/icons/hicolor/${size}x${size}/apps/org.swmcu.swmcu.png"
        fi
    fi
done
if [ -f "${ICON_SVG}" ]; then
    install -Dm0644 "${ICON_SVG}" "${FHS_ROOT}/usr/share/icons/hicolor/scalable/apps/org.swmcu.swmcu.svg"
    if [ -z "${ICON_PNG_FOR_APPIMAGE}" ] && command -v rsvg-convert >/dev/null 2>&1; then
        for size in "${ICON_SIZES[@]}"; do
            outdir="${FHS_ROOT}/usr/share/icons/hicolor/${size}x${size}/apps"
            mkdir -p "${outdir}"
            rsvg-convert -w "${size}" -h "${size}" "${ICON_SVG}" -o "${outdir}/org.swmcu.swmcu.png"
        done
        ICON_PNG_FOR_APPIMAGE="${FHS_ROOT}/usr/share/icons/hicolor/512x512/apps/org.swmcu.swmcu.png"
        swmcu_log "generated PNG icon sizes from resources/icons/swmcu.svg"
    fi
fi
if [ -z "${ICON_PNG_FOR_APPIMAGE}" ]; then
    swmcu_warn "no app icon PNG found (resources/icons/swmcu-{16..512}.png); AppImage packaging will be skipped"
fi

ARTIFACT_BASE="swmcu-${VERSION}-linux-${ARCH}"
ARTIFACTS=()

# ---------------------------------------------------------------------------
# 3. tar.gz: portable FHS tree with a top-level directory
# ---------------------------------------------------------------------------
if format_requested "tar.gz"; then
    TAR_ROOT="${WORK_DIR}/tar"
    TAR_NAME="${ARTIFACT_BASE}"
    mkdir -p "${TAR_ROOT}/${TAR_NAME}"
    cp -a "${FHS_ROOT}/usr" "${TAR_ROOT}/${TAR_NAME}/usr"
    cat > "${TAR_ROOT}/${TAR_NAME}/README.txt" <<EOF
swmcu ${VERSION} for Linux (${ARCH})
==================================================

This archive contains a staged /usr tree:

  usr/bin/swmcu                          executable
  usr/share/applications/                desktop entry
  usr/share/metainfo/                    AppStream metadata
  usr/share/icons/hicolor/               application icons
  usr/share/doc/swmcu/LICENSE            license

The executable expects a compatible Qt 6.8+ runtime (Core, Gui, Qml, Quick,
QuickControls2 and, when built with SWMCU_ENABLE_3D=ON, Quick3D and
ShaderTools) to be installed on the system. For a self-contained bundle use the
.AppImage artifact or the Flatpak manifest instead.

Run:        usr/bin/swmcu
Install:    copy usr/ into / (or use the .deb/.rpm packages) and run
            update-desktop-database and gtk-update-icon-cache if needed.
EOF
    TARBALL="${DIST_DIR}/${ARTIFACT_BASE}.tar.gz"
    tar -C "${TAR_ROOT}" -czf "${TARBALL}" "${TAR_NAME}"
    swmcu_log "created ${TARBALL}"
    ARTIFACTS+=("${TARBALL}")
fi

# ---------------------------------------------------------------------------
# 4. AppImage (linuxdeploy + linuxdeploy-plugin-qt)
# ---------------------------------------------------------------------------
if format_requested "appimage"; then
    LINUXDEPLOY_BIN="${LINUXDEPLOY:-}"
    if [ -z "${LINUXDEPLOY_BIN}" ] && command -v linuxdeploy >/dev/null 2>&1; then
        LINUXDEPLOY_BIN="$(command -v linuxdeploy)"
    fi
    if [ -z "${LINUXDEPLOY_BIN}" ] || [ ! -x "${LINUXDEPLOY_BIN}" ]; then
        if [ "${EXPLICIT_FORMATS}" -eq 1 ]; then
            swmcu_die "linuxdeploy not found; install linuxdeploy and linuxdeploy-plugin-qt, or set LINUXDEPLOY"
        fi
        swmcu_warn "linuxdeploy not found; skipping AppImage"
    elif [ -z "${ICON_PNG_FOR_APPIMAGE}" ]; then
        if [ "${EXPLICIT_FORMATS}" -eq 1 ]; then
            swmcu_die "an icon is required for the AppImage; add resources/icons/swmcu-512.png"
        fi
        swmcu_warn "skipping AppImage: app icon not available"
    else
        if [ -n "${LINUXDEPLOY_QT_PLUGIN:-}" ]; then
            [ -x "${LINUXDEPLOY_QT_PLUGIN}" ] || swmcu_die "LINUXDEPLOY_QT_PLUGIN is not executable: ${LINUXDEPLOY_QT_PLUGIN}"
            export PATH="$(dirname "${LINUXDEPLOY_QT_PLUGIN}"):${PATH}"
        fi

        APPIMAGE_WORK="${WORK_DIR}/appimage"
        APPDIR="${APPIMAGE_WORK}/swmcu.AppDir"
        mkdir -p "${APPDIR}/usr"
        cp -a "${FHS_ROOT}/usr/." "${APPDIR}/usr/"
        cp -f "${FHS_ROOT}/usr/share/applications/org.swmcu.swmcu.desktop" "${APPDIR}/org.swmcu.swmcu.desktop"
        cp -f "${ICON_PNG_FOR_APPIMAGE}" "${APPDIR}/org.swmcu.swmcu.png"
        cp -f "${ICON_PNG_FOR_APPIMAGE}" "${APPDIR}/.DirIcon"

        QMAKE_BIN=""
        for candidate in "${QT_PREFIX}/bin/qmake6" "${QT_PREFIX}/bin/qmake"; do
            if [ -x "${candidate}" ]; then QMAKE_BIN="${candidate}"; break; fi
        done
        [ -n "${QMAKE_BIN}" ] || swmcu_warn "qmake not found under ${QT_PREFIX}/bin; linuxdeploy-plugin-qt may fail to locate Qt"

        # APPIMAGE_EXTRACT_AND_RUN avoids FUSE requirements in containers/CI.
        export APPIMAGE_EXTRACT_AND_RUN=1
        if [ -n "${QMAKE_BIN}" ]; then export QMAKE="${QMAKE_BIN}"; fi
        if [ -d "${SWMCU_REPO_ROOT}/qml" ]; then
            export QML_SOURCES_PATHS="${SWMCU_REPO_ROOT}/qml"
        fi

        swmcu_log "running linuxdeploy with the Qt plugin"
        if ( cd "${APPIMAGE_WORK}" && "${LINUXDEPLOY_BIN}" \
                --appdir "${APPDIR}" \
                --executable "${APPDIR}/usr/bin/swmcu" \
                --desktop-file "${APPDIR}/org.swmcu.swmcu.desktop" \
                --icon-file "${APPDIR}/org.swmcu.swmcu.png" \
                --plugin qt \
                --output appimage ); then
            PRODUCED="$(find "${APPIMAGE_WORK}" -maxdepth 2 -name '*.AppImage' -type f | head -n 1)"
            if [ -n "${PRODUCED}" ] && [ -f "${PRODUCED}" ]; then
                APPIMAGE_OUT="${DIST_DIR}/${ARTIFACT_BASE}.AppImage"
                cp -f "${PRODUCED}" "${APPIMAGE_OUT}"
                chmod +x "${APPIMAGE_OUT}"
                swmcu_log "created ${APPIMAGE_OUT}"
                ARTIFACTS+=("${APPIMAGE_OUT}")
            elif [ "${EXPLICIT_FORMATS}" -eq 1 ]; then
                swmcu_die "linuxdeploy finished but no AppImage was produced"
            else
                swmcu_warn "linuxdeploy finished but no AppImage was found; skipping AppImage"
            fi
        elif [ "${EXPLICIT_FORMATS}" -eq 1 ]; then
            swmcu_die "linuxdeploy failed to build the AppImage"
        else
            swmcu_warn "linuxdeploy failed; skipping AppImage (tar.gz is still produced)"
        fi
    fi
fi

# ---------------------------------------------------------------------------
# 5. DEB / RPM via standalone CPack configuration
# ---------------------------------------------------------------------------
run_cpack() {
    local generator="$1" work_subdir="$2" pattern="$3" ext="$4"
    local cpack_work="${WORK_DIR}/${work_subdir}"
    mkdir -p "${cpack_work}"
    swmcu_log "running cpack generator ${generator}"
    if ! SWMCU_REPO_ROOT="${SWMCU_REPO_ROOT}" \
         SWMCU_STAGE_DIR="${FHS_ROOT}" \
         SWMCU_VERSION="${VERSION}" \
         SWMCU_ARCH="${ARCH}" \
         SWMCU_PACKAGE_CONTACT="${PACKAGE_CONTACT}" \
         SWMCU_HOMEPAGE_URL="${HOMEPAGE_URL}" \
         cpack --config "${SWMCU_REPO_ROOT}/packaging/linux/CPackConfig.cmake" \
               -G "${generator}" -B "${cpack_work}"; then
        return 1
    fi
    local produced
    produced="$(find "${cpack_work}" -maxdepth 1 -name "${pattern}" -type f | head -n 1)"
    if [ -z "${produced}" ]; then
        return 1
    fi
    local out="${DIST_DIR}/${ARTIFACT_BASE}.${ext}"
    cp -f "${produced}" "${out}"
    swmcu_log "created ${out}"
    ARTIFACTS+=("${out}")
    return 0
}

if format_requested "deb"; then
    if command -v cpack >/dev/null 2>&1 && command -v dpkg-deb >/dev/null 2>&1 && command -v dpkg-shlibdeps >/dev/null 2>&1; then
        if ! run_cpack "DEB" "cpack-deb" "*.deb" "deb"; then
            if [ "${EXPLICIT_FORMATS}" -eq 1 ]; then swmcu_die "CPack DEB generation failed"; fi
            swmcu_warn "CPack DEB generation failed; skipping .deb"
        fi
    else
        if [ "${EXPLICIT_FORMATS}" -eq 1 ]; then
            swmcu_die "DEB packaging requires cpack, dpkg-deb and dpkg-shlibdeps (install dpkg-dev)"
        fi
        swmcu_warn "cpack/dpkg tools not found; skipping .deb"
    fi
fi

if format_requested "rpm"; then
    if command -v cpack >/dev/null 2>&1 && command -v rpmbuild >/dev/null 2>&1; then
        if ! run_cpack "RPM" "cpack-rpm" "*.rpm" "rpm"; then
            if [ "${EXPLICIT_FORMATS}" -eq 1 ]; then swmcu_die "CPack RPM generation failed"; fi
            swmcu_warn "CPack RPM generation failed; skipping .rpm"
        fi
    else
        if [ "${EXPLICIT_FORMATS}" -eq 1 ]; then
            swmcu_die "RPM packaging requires cpack and rpmbuild (install rpm-build)"
        fi
        swmcu_warn "cpack/rpmbuild not found; skipping .rpm"
    fi
fi

# ---------------------------------------------------------------------------
# 6. Summary
# ---------------------------------------------------------------------------
if [ "${#ARTIFACTS[@]}" -eq 0 ]; then
    swmcu_die "no artifact was produced; check the requested formats and available tools"
fi

swmcu_log "done. Artifacts in ${DIST_DIR}:"
for artifact in "${ARTIFACTS[@]}"; do
    ls -lh "${artifact}"
done
