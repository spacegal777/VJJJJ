#!/bin/bash
# VJJJJ build helper for macOS (MAC_PORT.md step 1). The Windows equivalent is scripts/build.ps1.
#
#   scripts/build.sh                  # configure + build Debug + run tests
#   scripts/build.sh --config release # RelWithDebInfo
#   scripts/build.sh --no-test
#   scripts/build.sh --configure-only   # configure (installs vcpkg dependencies) only
#
# Needs Apple clang (Xcode or the Command Line Tools), CMake 3.28+, Ninja and a standalone vcpkg
# (VCPKG_ROOT, default ~/vcpkg) whose checkout contains the manifest's builtin-baseline commit.
set -euo pipefail

config=debug
run_tests=1
configure_only=0
while [[ $# -gt 0 ]]; do
    case "$1" in
        --config) config="$2"; shift 2 ;;
        --no-test) run_tests=0; shift ;;
        --configure-only) configure_only=1; shift ;;
        *) echo "unknown argument: $1" >&2; exit 1 ;;
    esac
done
case "$config" in debug|release) ;; *) echo "--config must be debug or release" >&2; exit 1 ;; esac

root="$(cd "$(dirname "$0")/.." && pwd)"
export VCPKG_ROOT="${VCPKG_ROOT:-$HOME/vcpkg}"
if [[ ! -x "$VCPKG_ROOT/vcpkg" ]]; then
    echo "vcpkg not found at $VCPKG_ROOT (set VCPKG_ROOT)" >&2
    exit 1
fi

# Keep vcpkg's caches inside the project's build directory, as build.ps1 does.
cache="$root/build/vcpkg-cache"
mkdir -p "$cache/registries" "$cache/downloads" "$cache/archives"
export X_VCPKG_REGISTRIES_CACHE="${X_VCPKG_REGISTRIES_CACHE:-$cache/registries}"
export VCPKG_DOWNLOADS="${VCPKG_DOWNLOADS:-$cache/downloads}"
export VCPKG_DEFAULT_BINARY_CACHE="${VCPKG_DEFAULT_BINARY_CACHE:-$cache/archives}"

cd "$root"
cmake --preset macos
[[ $configure_only -eq 1 ]] && exit 0
cmake --build --preset "macos-$config" -- -k 0 # report every error, not just the first
if [[ $run_tests -eq 1 ]]; then
    ctest --preset "macos-$config"
fi
