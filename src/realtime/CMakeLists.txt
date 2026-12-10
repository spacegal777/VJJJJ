add_library(vjjjj_realtime STATIC
    src/frame_stats.cpp
    src/render_loop.cpp
)
add_library(vjjjj::realtime ALIAS vjjjj_realtime)
target_include_directories(vjjjj_realtime PUBLIC include)
target_link_libraries(vjjjj_realtime PUBLIC vjjjj::rhi PRIVATE dwmapi avrt)
vjjjj_configure_target(vjjjj_realtime)
