add_library(vjjjj_core STATIC
    src/log.cpp
    src/object_id.cpp
    src/clock.cpp
)
add_library(vjjjj::core ALIAS vjjjj_core)
target_include_directories(vjjjj_core PUBLIC include)
vjjjj_configure_target(vjjjj_core)
