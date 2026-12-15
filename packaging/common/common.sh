# shellcheck shell=bash
# Shared helpers for the swmcu packaging scripts.
#
# Source this file from scripts/package-*.sh:
#   . "$(dirname "$0")/../packaging/common/common.sh"
#
# The helpers deliberately avoid hard-coded home directories and host names;
# they only use repository-relative paths, environment variables and commands
# found on PATH.

_swmcu_common_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SWMCU_REPO_ROOT="$(cd "${_swmcu_common_dir}/../.." && pwd)"
export SWMCU_REPO_ROOT

swmcu_log() {
    printf '[swmcu] %s\n' "$*"
}

swmcu_warn() {
    printf '[swmcu] warning: %s\n' "$*" >&2
}

swmcu_die() {
    printf '[swmcu] error: %s\n' "$*" >&2
    exit 1
}

swmcu_require_cmd() {
    local cmd="$1"
    local hint="${2:-}"
    if ! command -v "${cmd}" >/dev/null 2>&1; then
        if [ -n "${hint}" ]; then
            swmcu_die "required command not found: ${cmd} (${hint})"
        fi
        swmcu_die "required command not found: ${cmd}"
    fi
}

swmcu_is_true() {
    case "${1:-}" in
        1|on|ON|On|true|TRUE|True|yes|YES|Yes) return 0 ;;
        *) return 1 ;;
    esac
}

# Print the application version. Precedence:
#   1. SWMCU_VERSION environment variable
#   2. VERSION argument of project(...) in the top-level CMakeLists.txt
#   3. 1.0.0
swmcu_version() {
    if [ -n "${SWMCU_VERSION:-}" ]; then
        printf '%s\n' "${SWMCU_VERSION}"
        return 0
    fi
    local cmake_file="${SWMCU_REPO_ROOT}/CMakeLists.txt"
    local detected=""
    if [ -f "${cmake_file}" ]; then
        detected="$(sed -nE 's/^[[:space:]]*project[[:space:]]*\([^)]*VERSION[[:space:]]+([0-9]+(\.[0-9]+){1,2}).*/\1/p' "${cmake_file}" | head -n 1)"
    fi
    printf '%s\n' "${detected:-1.0.0}"
}

# Print the canonical reverse-DNS application identifier.
swmcu_app_id() {
    printf '%s\n' "${SWMCU_APP_ID:-org.swmcu.swmcu}"
}

# Print a normalized artifact architecture name for the current host.
swmcu_host_arch() {
    local machine
    machine="$(uname -m 2>/dev/null || printf 'unknown')"
    case "${machine}" in
        arm64|aarch64|armv8*) printf 'arm64\n' ;;
        x86_64|amd64) printf 'x86_64\n' ;;
        i386|i486|i586|i686) printf 'x86\n' ;;
        riscv64) printf 'riscv64\n' ;;
        loongarch64) printf 'loongarch64\n' ;;
        *) printf '%s\n' "${machine}" ;;
    esac
}

# Resolve a Qt installation prefix.
# Usage: swmcu_qt_prefix <specific-env-var> <label> [allow-path-fallback]
#
# Resolution order:
#   1. the value of the named environment variable (for example QT_MACOS_PATH),
#   2. QT_ROOT_DIR (set by the install-qt-action CI action and by many kits),
#   3. when allow-path-fallback is "1" (the default), qtpaths6/qmake6 on PATH.
swmcu_qt_prefix() {
    local specific_env="$1"
    local label="$2"
    local allow_path_fallback="${3:-1}"
    local prefix=""

    if [ -n "${specific_env}" ]; then
        # Indirect expansion via eval keeps the script compatible with bash 3.2
        # (the system bash on macOS), where ${!name:-} is not supported.
        eval "prefix=\${${specific_env}:-}"
    fi
    if [ -z "${prefix}" ] && [ -n "${QT_ROOT_DIR:-}" ]; then
        prefix="${QT_ROOT_DIR}"
    fi
    if [ -z "${prefix}" ] && [ "${allow_path_fallback}" = "1" ]; then
        if command -v qtpaths6 >/dev/null 2>&1; then
            prefix="$(qtpaths6 --query QT_INSTALL_PREFIX 2>/dev/null || true)"
        fi
        if [ -z "${prefix}" ] && command -v qmake6 >/dev/null 2>&1; then
            prefix="$(qmake6 -query QT_INSTALL_PREFIX 2>/dev/null || true)"
        fi
    fi

    if [ -z "${prefix}" ]; then
        swmcu_die "${label} not found. Set ${specific_env} or QT_ROOT_DIR to the Qt installation prefix."
    fi
    if [ ! -d "${prefix}" ]; then
        swmcu_die "${label} prefix does not exist: ${prefix}"
    fi
    printf '%s\n' "${prefix}"
}

# Print the first existing path from the arguments, or fail.
swmcu_first_existing() {
    local path
    for path in "$@"; do
        if [ -e "${path}" ]; then
            printf '%s\n' "${path}"
            return 0
        fi
    done
    return 1
}

# Default dist directory (repository-relative unless overridden).
swmcu_dist_dir() {
    printf '%s\n' "${SWMCU_DIST_DIR:-${SWMCU_REPO_ROOT}/dist}"
}

# Default build directory (repository-relative unless overridden).
swmcu_build_dir() {
    printf '%s\n' "${SWMCU_BUILD_DIR:-${SWMCU_REPO_ROOT}/build}"
}

# Echo a command and run it.
swmcu_run() {
    swmcu_log "run: $*"
    "$@"
}

# Print a short help header shared by the package scripts.
swmcu_print_common_options() {
    cat <<'EOF'
  --build-dir DIR     Build directory (default: $SWMCU_BUILD_DIR or <repo>/build)
  --dist-dir DIR      Output directory for artifacts (default: $SWMCU_DIST_DIR or <repo>/dist)
  --version VER       Override the version read from CMakeLists.txt (env: SWMCU_VERSION)
  --skip-build        Reuse an existing build directory; do not configure or build
  --reconfigure       Force CMake to re-run configuration in the build directory
  -h, --help          Show this help
EOF
}
