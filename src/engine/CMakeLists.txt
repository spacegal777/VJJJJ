# DXC wrapper and HLSL -> SPIR-V -> MSL translation (ADR-049, ADR-050, ADR-051). Portable code,
# built on every platform: the Windows tests prove every library shader translates, the macOS
# tests also compile the MSL with Metal.
add_library(vjjjj_shader_cross STATIC
    src/shader_cross.cpp
    src/dxc.cpp
)
add_library(vjjjj::shader_cross ALIAS vjjjj_shader_cross)
target_include_directories(vjjjj_shader_cross PUBLIC include)
if(VJJJJ_PLATFORM_WINDOWS)
    target_sources(vjjjj_shader_cross PRIVATE src/dxc_load_win.cpp)
    # dxcapi.h only; dxcompiler.dll is loaded at run time and copied next to executables.
    set(VJJJJ_DXC_INCLUDE ${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/include/directx-dxc)
    set(VJJJJ_DXC_RUNTIME ${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/bin/dxcompiler.dll
                          ${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/bin/dxil.dll)
else()
    target_sources(vjjjj_shader_cross PRIVATE src/dxc_load_mac.cpp)
    # vcpkg's directx-dxc port has no macOS build: scripts/build_dxc.sh builds DXC from source
    # into this folder (include/dxc, lib/libdxcompiler.dylib). ADR-051.
    set(VJJJJ_DXC_DIR "$ENV{VJJJJ_DXC_DIR}" CACHE PATH "DXC built by scripts/build_dxc.sh")
    if(NOT EXISTS "${VJJJJ_DXC_DIR}/lib/libdxcompiler.dylib" OR NOT EXISTS "${VJJJJ_DXC_DIR}/include/dxc/dxcapi.h")
        message(FATAL_ERROR "DXC not found in VJJJJ_DXC_DIR='${VJJJJ_DXC_DIR}'. Build it with scripts/build_dxc.sh <dir> "
                            "and set VJJJJ_DXC_DIR (MAC_PORT.md step 3).")
    endif()
    set(VJJJJ_DXC_INCLUDE ${VJJJJ_DXC_DIR}/include/dxc)
    set(VJJJJ_DXC_RUNTIME ${VJJJJ_DXC_DIR}/lib/libdxcompiler.dylib)
endif()
set(VJJJJ_DXC_INCLUDE ${VJJJJ_DXC_INCLUDE} PARENT_SCOPE)
set(VJJJJ_DXC_RUNTIME ${VJJJJ_DXC_RUNTIME} PARENT_SCOPE)
target_include_directories(vjjjj_shader_cross SYSTEM PRIVATE ${VJJJJ_DXC_INCLUDE})
find_package(spirv_cross_core CONFIG REQUIRED)
find_package(spirv_cross_glsl CONFIG REQUIRED)
find_package(spirv_cross_msl CONFIG REQUIRED)
target_link_libraries(vjjjj_shader_cross PRIVATE spirv-cross-msl spirv-cross-glsl spirv-cross-core)
vjjjj_configure_target(vjjjj_shader_cross)

# Helper for executables that run the engine: copy the DXC runtime next to them.
function(vjjjj_copy_dxc target)
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${VJJJJ_DXC_RUNTIME} $<TARGET_FILE_DIR:${target}>)
endfunction()

# The GPU engine: one backend per platform (ADR-049). The recorder (video encoding of the output)
# is Windows-only until MAC_PORT.md step 6.
add_library(vjjjj_engine STATIC
    src/shader_library.cpp
    src/graph_runtime.cpp
    src/flash_guard.cpp
)
if(VJJJJ_PLATFORM_WINDOWS)
    target_sources(vjjjj_engine PRIVATE
        src/gpu_context_d3d12.cpp
        src/shader_library_d3d12.cpp
        src/recorder.cpp)
else()
    target_sources(vjjjj_engine PRIVATE
        src/gpu_context_metal.mm
        src/shader_library_metal.mm)
    set_source_files_properties(src/gpu_context_metal.mm src/shader_library_metal.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc)
    target_link_libraries(vjjjj_engine PRIVATE "-framework Metal" "-framework Foundation")
endif()
add_library(vjjjj::engine ALIAS vjjjj_engine)
target_include_directories(vjjjj_engine PUBLIC include)
target_link_libraries(vjjjj_engine
    PUBLIC vjjjj::rhi vjjjj::graph vjjjj::shader_cross
    PRIVATE vjjjj::media vjjjj::control)
vjjjj_configure_target(vjjjj_engine)
