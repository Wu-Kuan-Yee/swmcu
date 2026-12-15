# Standalone CPack configuration for swmcu on Linux (DEB and RPM).
#
# Used by scripts/package-linux.sh, which stages an FHS tree under
# <stage>/usr and invokes CPack with the SWMCU_* environment variables set:
#
#   SWMCU_REPO_ROOT=<repo> SWMCU_STAGE_DIR=<stage> SWMCU_VERSION=<version> \
#   SWMCU_ARCH=<arch> \
#   cpack --config packaging/linux/CPackConfig.cmake -G DEB -B <work>
#
# (CPack's -D option is evaluated after the configuration file, so the inputs
# are passed through the environment instead.)
#
# The same file can be used with -G TGZ to inspect the staged layout without
# needing dpkg or rpmbuild:
#
#   SWMCU_STAGE_DIR=/tmp/swmcu-stage cpack --config packaging/linux/CPackConfig.cmake \
#       -G TGZ -B /tmp/cpack-out
#
# The resulting .deb/.rpm packages install into /usr and rely on the Qt 6.8+
# runtime provided by the distribution (shared-library dependencies are
# detected automatically). Use the AppImage or Flatpak artifacts for fully
# self-contained Linux bundles.

macro(_swmcu_cpack_env var)
    if(NOT DEFINED "${var}" AND DEFINED ENV{${var}} AND NOT "$ENV{${var}}" STREQUAL "")
        set("${var}" "$ENV{${var}}")
    endif()
endmacro()

_swmcu_cpack_env(SWMCU_REPO_ROOT)
_swmcu_cpack_env(SWMCU_STAGE_DIR)
_swmcu_cpack_env(SWMCU_VERSION)
_swmcu_cpack_env(SWMCU_ARCH)
_swmcu_cpack_env(SWMCU_PACKAGE_CONTACT)
_swmcu_cpack_env(SWMCU_HOMEPAGE_URL)
if(NOT DEFINED SWMCU_HOMEPAGE_URL OR "${SWMCU_HOMEPAGE_URL}" STREQUAL "")
    set(SWMCU_HOMEPAGE_URL "https://swmcu.org")
endif()

if(NOT DEFINED SWMCU_STAGE_DIR OR "${SWMCU_STAGE_DIR}" STREQUAL "")
    message(FATAL_ERROR "SWMCU_STAGE_DIR must be set (environment variable or CMake variable)")
endif()
if(NOT DEFINED SWMCU_REPO_ROOT OR "${SWMCU_REPO_ROOT}" STREQUAL "")
    get_filename_component(SWMCU_REPO_ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
endif()
if(NOT DEFINED SWMCU_VERSION OR "${SWMCU_VERSION}" STREQUAL "")
    set(SWMCU_VERSION "1.0.0")
endif()
if(NOT DEFINED SWMCU_ARCH OR "${SWMCU_ARCH}" STREQUAL "")
    set(SWMCU_ARCH "x86_64")
endif()
if(NOT DEFINED SWMCU_PACKAGE_CONTACT OR "${SWMCU_PACKAGE_CONTACT}" STREQUAL "")
    set(SWMCU_PACKAGE_CONTACT "swmcu maintainers <maintainers@swmcu.invalid>")
endif()

set(CPACK_PACKAGE_NAME "swmcu")
set(CPACK_PACKAGE_VENDOR "swmcu")
set(CPACK_PACKAGE_VERSION "${SWMCU_VERSION}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Cross-platform MCU and electronics simulator with a 3D workbench")
set(CPACK_PACKAGE_CONTACT "${SWMCU_PACKAGE_CONTACT}")
set(CPACK_PACKAGE_FILE_NAME "swmcu-${SWMCU_VERSION}-linux-${SWMCU_ARCH}")
set(CPACK_RESOURCE_FILE_LICENSE "${SWMCU_REPO_ROOT}/LICENSE")
if(EXISTS "${SWMCU_REPO_ROOT}/packaging/linux/package-description.txt")
    set(CPACK_PACKAGE_DESCRIPTION_FILE "${SWMCU_REPO_ROOT}/packaging/linux/package-description.txt")
endif()

# Package the staged /usr tree exactly as laid out on the target system.
set(CPACK_PACKAGING_INSTALL_PREFIX "/")
set(CPACK_INSTALLED_DIRECTORIES "${SWMCU_STAGE_DIR};/")
set(CPACK_STRIP_FILES TRUE)
set(CPACK_VERBATIM_VARIABLES TRUE)

# --- DEB -------------------------------------------------------------------
set(CPACK_DEBIAN_PACKAGE_SECTION "devel")
set(CPACK_DEBIAN_PACKAGE_PRIORITY "optional")
set(CPACK_DEBIAN_PACKAGE_MAINTAINER "${SWMCU_PACKAGE_CONTACT}")
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
set(CPACK_DEBIAN_PACKAGE_GENERATE_SHLIBS ON)
set(CPACK_DEBIAN_PACKAGE_GENERATE_SHLIBS_POLICY ">=")
set(CPACK_DEBIAN_PACKAGE_HOMEPAGE "${SWMCU_HOMEPAGE_URL}")

# --- RPM -------------------------------------------------------------------
set(CPACK_RPM_PACKAGE_LICENSE "MIT")
set(CPACK_RPM_PACKAGE_GROUP "Development/Tools")
set(CPACK_RPM_PACKAGE_SUMMARY "${CPACK_PACKAGE_DESCRIPTION_SUMMARY}")
set(CPACK_RPM_PACKAGE_AUTOREQ "yes")
set(CPACK_RPM_PACKAGE_AUTOPROV "yes")
set(CPACK_RPM_PACKAGE_RELOCATABLE OFF)
