add_library(vjjjj_rhi STATIC
    src/device_d3d12.cpp
    src/swapchain.cpp
    src/gpu_timer.cpp
)
add_library(vjjjj::rhi ALIAS vjjjj_rhi)
target_include_directories(vjjjj_rhi PUBLIC include)
target_link_libraries(vjjjj_rhi PUBLIC vjjjj::core d3d12 dxgi dxguid)
vjjjj_configure_target(vjjjj_rhi)
