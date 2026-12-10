#include "dxc_load.hpp"

#include <windows.h>

namespace vjjjj::engine::detail {

const DxcLibrary& load_dxc_library() {
    static const DxcLibrary lib = [] {
        DxcLibrary r;
        HMODULE m = LoadLibraryW(L"dxcompiler.dll");
        if (!m) {
            r.error = "dxcompiler.dll not found next to the executable";
            return r;
        }
        r.create_instance = reinterpret_cast<void*>(GetProcAddress(m, "DxcCreateInstance"));
        if (!r.create_instance) {
            r.error = "DxcCreateInstance missing in dxcompiler.dll";
            return r;
        }
        wchar_t dll[MAX_PATH] = {};
        GetModuleFileNameW(m, dll, MAX_PATH);
        WIN32_FILE_ATTRIBUTE_DATA fa{};
        if (GetFileAttributesExW(dll, GetFileExInfoStandard, &fa)) {
            r.compiler_id = (static_cast<std::uint64_t>(fa.nFileSizeHigh) << 32 | fa.nFileSizeLow) ^
                            (static_cast<std::uint64_t>(fa.ftLastWriteTime.dwHighDateTime) << 32 | fa.ftLastWriteTime.dwLowDateTime) * 31;
        }
        return r;
    }();
    return lib;
}

} // namespace vjjjj::engine::detail
