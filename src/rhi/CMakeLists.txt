if(VJJJJ_PLATFORM_WINDOWS)
    add_library(vjjjj_rhi STATIC
        src/device_d3d12.cpp
        src/swapchain.cpp
        src/gpu_timer.cpp
    )
    target_link_libraries(vjjjj_rhi PUBLIC vjjjj::core d3d12 dxgi dxguid)
else()
    # Metal (MAC_PORT.md steps 4-5). GPU time comes from command-buffer timestamps (render loop).
    add_library(vjjjj_rhi STATIC
        src/device_metal.mm
        src/swapchain_metal.mm
    )
    target_compile_options(vjjjj_rhi PRIVATE -fobjc-arc)
    target_link_libraries(vjjjj_rhi PUBLIC vjjjj::core "-framework Metal" "-framework QuartzCore" "-framework CoreGraphics" "-framework Foundation" "-framework CoreFoundation")
endif()
add_library(vjjjj::rhi ALIAS vjjjj_rhi)
target_include_directories(vjjjj_rhi PUBLIC include)
vjjjj_configure_target(vjjjj_rhi)
