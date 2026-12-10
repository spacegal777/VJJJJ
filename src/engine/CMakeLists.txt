add_library(vjjjj_engine STATIC
    src/gpu_context.cpp
    src/shader_library.cpp
    src/graph_runtime.cpp
    src/recorder.cpp
    src/flash_guard.cpp
    src/shader_cross.cpp
)
add_library(vjjjj::engine ALIAS vjjjj_engine)
target_include_directories(vjjjj_engine PUBLIC include)
target_link_libraries(vjjjj_engine
    PUBLIC vjjjj::rhi vjjjj::graph
    PRIVATE vjjjj::media vjjjj::control)
# dxcapi.h only; dxcompiler.dll is loaded at run time and copied next to executables.
target_include_directories(vjjjj_engine PRIVATE ${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/include/directx-dxc)
# HLSL -> SPIR-V -> MSL for the macOS port (ADR-049, ADR-050). Portable code, built on every platform
# so the Windows tests check that every library shader translates.
find_package(spirv_cross_core CONFIG REQUIRED)
find_package(spirv_cross_glsl CONFIG REQUIRED)
find_package(spirv_cross_msl CONFIG REQUIRED)
target_link_libraries(vjjjj_engine PRIVATE spirv-cross-msl spirv-cross-glsl spirv-cross-core)
vjjjj_configure_target(vjjjj_engine)

# Helper for executables that run the engine: copy the DXC runtime next to them.
function(vjjjj_copy_dxc target)
    set(_bin ${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/bin)
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_bin}/dxcompiler.dll ${_bin}/dxil.dll $<TARGET_FILE_DIR:${target}>)
endfunction()
