add_library(vjjjj_control STATIC
    src/midi.cpp
    src/osc.cpp
    src/audio.cpp
    src/modulation.cpp
    src/timeline.cpp
    src/cues.cpp
    src/sequencer.cpp
    src/keys.cpp
    src/sections.cpp
)
add_library(vjjjj::control ALIAS vjjjj_control)
target_include_directories(vjjjj_control PUBLIC include)
target_link_libraries(vjjjj_control PUBLIC vjjjj::doc PRIVATE winmm ws2_32 ole32)
vjjjj_configure_target(vjjjj_control)
