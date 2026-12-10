#pragma once
// Platform part of the DXC wrapper: finding and loading the compiler library.
// dxc_load_win.cpp (LoadLibrary) and dxc_load_mac.cpp (dlopen) implement it.

#include <cstdint>
#include <string>

namespace vjjjj::engine::detail {

struct DxcLibrary {
    void* create_instance = nullptr; // DxcCreateInstanceProc
    std::uint64_t compiler_id = 0;
    std::string error;               // set when create_instance is null
};

// Loads the library on the first call; later calls return the same result. Thread-safe.
const DxcLibrary& load_dxc_library();

} // namespace vjjjj::engine::detail
