#!/bin/bash
# Builds the macOS distribution (MAC_PORT.md step 7; the Windows equivalent is scripts/package.ps1):
#   build/dist/VJJJJ-<version>-macos-arm64.zip          VJJJJ.app, ad-hoc signed
#   build/dist/VJJJJ-<version>-ffmpeg-source-macos.zip  complete corresponding source of the FFmpeg dylibs (LGPL)
#
#   scripts/package.sh             # Release build + tests, then package
#   scripts/package.sh --no-build  # package the existing Release build
#
# VJJJJ_DXC_DIR must point at the DXC build (scripts/build_dxc.sh), as for the build itself.
set -euo pipefail

build=1
[[ "${1:-}" == "--no-build" ]] && build=0
root="$(cd "$(dirname "$0")/.." && pwd)"
if [[ $build == 1 ]]; then
    "$root/scripts/build.sh" --config release
fi
: "${VJJJJ_DXC_DIR:?set VJJJJ_DXC_DIR to the DXC build (scripts/build_dxc.sh)}"

version="$(sed -n 's/^ *"version": *"\([^"]*\)".*/\1/p' "$root/vcpkg.json" | head -n 1)"
bin="$root/build/macos/bin/RelWithDebInfo"
installed="$root/build/macos/vcpkg_installed"
triplet=arm64-osx-vjjjj
dist="$root/build/dist"
name="VJJJJ-$version-macos-arm64"
stage="$dist/$name"
app="$stage/VJJJJ.app"
[[ -x "$bin/vjjjj_dev" ]] || { echo "no Release build in $bin" >&2; exit 1; }

rm -rf "$stage"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Frameworks" "$app/Contents/Resources/licenses" "$app/Contents/Resources/examples"

# Executable, shaders, examples.
cp "$bin/vjjjj_dev" "$app/Contents/MacOS/VJJJJ"
cp -R "$bin/shaders" "$app/Contents/Resources/shaders"
cp "$root/examples/showcase.vjjjj" "$app/Contents/Resources/examples/"

# Dylibs: DXC, and the FFmpeg libraries the executable links (and those they link).
cp -L "$VJJJJ_DXC_DIR/lib/libdxcompiler.dylib" "$app/Contents/Frameworks/"
copy_rpath_deps() { # copies the @rpath/*.dylib dependencies of $1 from the vcpkg lib folder
    otool -L "$1" | awk '/@rpath\/lib(av|sw)[a-z]*\.[0-9]+\.dylib/ {print $1}' | while read -r dep; do
        local lib="${dep#@rpath/}"
        if [[ ! -e "$app/Contents/Frameworks/$lib" ]]; then
            cp -L "$installed/$triplet/lib/$lib" "$app/Contents/Frameworks/$lib"
            chmod u+w "$app/Contents/Frameworks/$lib"
            copy_rpath_deps "$app/Contents/Frameworks/$lib"
        fi
    done
}
copy_rpath_deps "$app/Contents/MacOS/VJJJJ"
ls "$app/Contents/Frameworks" | grep -q '^libavcodec' || { echo "FFmpeg dylibs not found: is FFmpeg dynamically linked (triplet $triplet)?" >&2; exit 1; }

# Load paths: only the bundle's Frameworks folder (drop the build machine's absolute paths).
exe="$app/Contents/MacOS/VJJJJ"
otool -l "$exe" | awk '/LC_RPATH/ {getline; getline; print $2}' | while read -r p; do
    install_name_tool -delete_rpath "$p" "$exe"
done
install_name_tool -add_rpath "@executable_path/../Frameworks" "$exe"
for lib in "$app/Contents/Frameworks/"*.dylib; do
    otool -l "$lib" | awk '/LC_RPATH/ {getline; getline; print $2}' | while read -r p; do
        [[ "$p" == /* ]] && install_name_tool -delete_rpath "$p" "$lib"
    done
    otool -l "$lib" | grep -q "@loader_path" || install_name_tool -add_rpath "@loader_path" "$lib" 2>/dev/null || true
done

# Icon from logo.png.
iconset="$dist/VJJJJ.iconset"
rm -rf "$iconset" && mkdir -p "$iconset"
for s in 16 32 128 256 512; do
    sips -z $s $s "$root/src/shell/dev/logo.png" --out "$iconset/icon_${s}x${s}.png" >/dev/null
    sips -z $((s * 2)) $((s * 2)) "$root/src/shell/dev/logo.png" --out "$iconset/icon_${s}x${s}@2x.png" >/dev/null
done
iconutil -c icns "$iconset" -o "$app/Contents/Resources/VJJJJ.icns"
rm -rf "$iconset"

cat > "$app/Contents/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleName</key><string>VJJJJ</string>
    <key>CFBundleDisplayName</key><string>VJJJJ</string>
    <key>CFBundleIdentifier</key><string>app.vjjjj.VJJJJ</string>
    <key>CFBundleExecutable</key><string>VJJJJ</string>
    <key>CFBundleIconFile</key><string>VJJJJ</string>
    <key>CFBundlePackageType</key><string>APPL</string>
    <key>CFBundleShortVersionString</key><string>$version</string>
    <key>CFBundleVersion</key><string>$version</string>
    <key>LSMinimumSystemVersion</key><string>14.0</string>
    <key>LSApplicationCategoryType</key><string>public.app-category.entertainment</string>
    <key>NSHighResolutionCapable</key><true/>
    <key>NSPrincipalClass</key><string>NSApplication</string>
    <key>NSMicrophoneUsageDescription</key><string>VJJJJ analyses the audio input to drive visuals (beat, levels, spectrum). Nothing is recorded or sent anywhere.</string>
</dict>
</plist>
PLIST

# Documents and licenses.
for f in README.txt LICENSE.txt THIRD_PARTY_NOTICES.txt; do cp "$root/packaging/$f" "$stage/"; done
share="$installed/$triplet/share"
for pkg in ffmpeg imgui imgui-node-editor nlohmann-json spirv-cross; do
    cp "$share/$pkg/copyright" "$app/Contents/Resources/licenses/$pkg.txt"
done
cp "$VJJJJ_DXC_DIR/LICENSE.TXT" "$app/Contents/Resources/licenses/dxc-LICENSE.txt"
ffsrc="$(ls -d "$installed"/vcpkg/blds/ffmpeg/src/*.clean 2>/dev/null | head -n 1 || true)"
[[ -n "$ffsrc" ]] || { echo "vcpkg build tree for ffmpeg not found (needed for the license text and source)" >&2; exit 1; }
cp "$ffsrc/COPYING.LGPLv2.1" "$app/Contents/Resources/licenses/ffmpeg-LGPL-2.1.txt"

# The FFmpeg build must stay LGPL (CLAUDE.md): refuse to package a GPL or non-free build.
configure="$(head -n 1 "$installed/vcpkg/blds/ffmpeg/$triplet-rel/ffbuild/config.log" | sed 's/^# //')"
if grep -qE -- '--enable-(gpl|nonfree|version3)' <<<"$configure"; then
    echo "FFmpeg build is not LGPL 2.1: $configure" >&2
    exit 1
fi

# Ad-hoc signature (no Apple Developer account: Gatekeeper asks once, see DISTRIBUTION.md).
for lib in "$app/Contents/Frameworks/"*.dylib; do codesign --force --sign - "$lib"; done
codesign --force --sign - "$app"
codesign --verify --strict --verbose=1 "$app"

# Complete corresponding source of the FFmpeg dylibs: the patched tree that was compiled, plus how.
src_name="VJJJJ-$version-ffmpeg-source-macos"
src_stage="$dist/$src_name"
rm -rf "$src_stage" && mkdir -p "$src_stage"
cp -R "$ffsrc" "$src_stage/ffmpeg-vcpkg"
cat > "$src_stage/BUILD.txt" <<TXT
Source code of the FFmpeg dylibs shipped with VJJJJ $version for macOS (libavcodec, libavformat,
libavutil, libswscale in VJJJJ.app/Contents/Frameworks). The tree has the vcpkg port patches
already applied. It was configured with:
$configure
and built with Apple clang through vcpkg (baseline 2025.08.27, port "ffmpeg" with features
avcodec, avformat, swscale; triplet $triplet, dynamic). License: LGPL 2.1 or later
(see COPYING.LGPLv2.1). To use a different FFmpeg build, replace the dylibs in
VJJJJ.app/Contents/Frameworks with ABI-compatible ones and re-sign the app (codesign -s - --force).
TXT

zip="$dist/$name.zip"
src_zip="$dist/$src_name.zip"
rm -f "$zip" "$src_zip"
(cd "$stage" && ditto -c -k --sequesterRsrc --keepParent VJJJJ.app "$zip")
(cd "$stage" && zip -q "$zip" README.txt LICENSE.txt THIRD_PARTY_NOTICES.txt)
(cd "$dist" && ditto -c -k --keepParent "$src_name" "$src_zip")
for z in "$zip" "$src_zip"; do echo "$z  $(du -h "$z" | cut -f1)"; done
