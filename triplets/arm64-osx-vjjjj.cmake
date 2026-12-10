# vcpkg triplet for the macOS build (ADR-006, ADR-049): everything static like arm64-osx, except
# FFmpeg, which must be dynamically linked so users keep the LGPL right to replace it. The app
# bundle ships the FFmpeg dylibs in Contents/Frameworks (scripts/package.sh).
set(VCPKG_TARGET_ARCHITECTURE arm64)
set(VCPKG_CRT_LINKAGE dynamic)
set(VCPKG_LIBRARY_LINKAGE static)
if(PORT STREQUAL "ffmpeg")
    set(VCPKG_LIBRARY_LINKAGE dynamic)
endif()
set(VCPKG_CMAKE_SYSTEM_NAME Darwin)
set(VCPKG_OSX_ARCHITECTURES arm64)
set(VCPKG_OSX_DEPLOYMENT_TARGET 14.0)
