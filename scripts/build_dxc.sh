#!/bin/bash
# Builds the DirectX Shader Compiler (libdxcompiler.dylib) from source for macOS (ADR-051).
# vcpkg's directx-dxc port has no macOS build and DXC publishes no macOS binaries.
#
#   scripts/build_dxc.sh <install-dir>
#
# The result is <install-dir>/include/dxc/*.h, <install-dir>/lib/libdxcompiler.dylib and
# <install-dir>/LICENSE.TXT. Point VJJJJ_DXC_DIR at <install-dir> when configuring VJJJJ.
# Needs git, CMake, Ninja and Apple clang. Takes about an hour on a 3-core machine.
set -euo pipefail

tag=v1.8.2505 # the release vcpkg's directx-dxc port uses on Windows (baseline 2025.08.27)
[[ $# -eq 1 ]] || { echo "usage: $0 <install-dir>" >&2; exit 1; }
out="$1"
root="$(cd "$(dirname "$0")/.." && pwd)"
work="${DXC_WORK_DIR:-$root/build/dxc-src}"

if [[ ! -d "$work/src/.git" ]]; then
    git clone --depth 1 --branch "$tag" --recurse-submodules --shallow-submodules \
        https://github.com/microsoft/DirectXShaderCompiler.git "$work/src"
fi
cmake -S "$work/src" -B "$work/build" -G Ninja \
    -C "$work/src/cmake/caches/PredefinedParams.cmake" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_OSX_ARCHITECTURES=arm64 \
    -DCMAKE_OSX_DEPLOYMENT_TARGET=14.0 \
    -DLLVM_APPEND_VC_REV=OFF \
    -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
    -DHLSL_INCLUDE_TESTS=OFF -DSPIRV_BUILD_TESTS=OFF -DLLVM_INCLUDE_TESTS=OFF -DCLANG_INCLUDE_TESTS=OFF
ninja -C "$work/build" dxcompiler

mkdir -p "$out/include/dxc" "$out/lib"
for h in dxcapi.h dxcerrors.h dxcisense.h WinAdapter.h; do
    cp "$work/src/include/dxc/$h" "$out/include/dxc/"
done
cp -L "$work/build/lib/libdxcompiler.dylib" "$out/lib/libdxcompiler.dylib"
install_name_tool -id @rpath/libdxcompiler.dylib "$out/lib/libdxcompiler.dylib"
cp "$work/src/LICENSE.TXT" "$out/LICENSE.TXT"
echo "$tag" > "$out/VERSION"
otool -L "$out/lib/libdxcompiler.dylib"
