if(WIN32)
    set(_vjjjj_core_platform src/clock_win.cpp src/platform_win.cpp)
elseif(APPLE)
    set(_vjjjj_core_platform src/clock_mac.cpp src/platform_mac.cpp)
endif()

add_library(vjjjj_core STATIC
    src/log.cpp
    src/object_id.cpp
    ${_vjjjj_core_platform}
)
add_library(vjjjj::core ALIAS vjjjj_core)
target_include_directories(vjjjj_core PUBLIC include)
if(WIN32)
    target_link_libraries(vjjjj_core PRIVATE shell32 ole32) # SHGetKnownFolderPath, CoTaskMemFree
endif()
vjjjj_configure_target(vjjjj_core)
