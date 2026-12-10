find_package(nlohmann_json CONFIG REQUIRED)

add_library(vjjjj_doc STATIC
    src/document.cpp
    src/commands.cpp
    src/history.cpp
    src/serialize.cpp
    src/collect.cpp
)
add_library(vjjjj::doc ALIAS vjjjj_doc)
target_include_directories(vjjjj_doc PUBLIC include)
target_link_libraries(vjjjj_doc PUBLIC vjjjj::core PRIVATE nlohmann_json::nlohmann_json)
vjjjj_configure_target(vjjjj_doc)
