find_package(nlohmann_json CONFIG REQUIRED)

add_library(vjjjj_graph STATIC
    src/shader_meta.cpp
    src/registry.cpp
    src/planner.cpp
    src/layout.cpp
)
add_library(vjjjj::graph ALIAS vjjjj_graph)
target_include_directories(vjjjj_graph PUBLIC include)
target_link_libraries(vjjjj_graph PUBLIC vjjjj::doc PRIVATE nlohmann_json::nlohmann_json)
vjjjj_configure_target(vjjjj_graph)
