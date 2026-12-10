#include "dxc_load.hpp"

#include <dlfcn.h>
#include <sys/stat.h>

namespace vjjjj::engine::detail {

const DxcLibrary& load_dxc_library() {
    static const DxcLibrary lib = [] {
        DxcLibrary r;
        // Next to the executable (dev builds, tests) or in VJJJJ.app/Contents/Frameworks.
        const char* candidates[] = {"@executable_path/libdxcompiler.dylib", "@executable_path/../Frameworks/libdxcompiler.dylib"};
        void* handle = nullptr;
        std::string last_error;
        for (const char* path : candidates) {
            handle = dlopen(path, RTLD_NOW | RTLD_LOCAL);
            if (handle) break;
            if (const char* e = dlerror()) last_error = e;
        }
        if (!handle) {
            r.error = "libdxcompiler.dylib not found next to the executable or in ../Frameworks";
            if (!last_error.empty()) r.error += " (" + last_error + ")";
            return r;
        }
        r.create_instance = dlsym(handle, "DxcCreateInstance");
        if (!r.create_instance) {
            r.error = "DxcCreateInstance missing in libdxcompiler.dylib";
            return r;
        }
        Dl_info info{};
        struct stat st{};
        if (dladdr(r.create_instance, &info) && info.dli_fname && stat(info.dli_fname, &st) == 0) {
            r.compiler_id = static_cast<std::uint64_t>(st.st_size) ^ static_cast<std::uint64_t>(st.st_mtimespec.tv_sec) * 31;
        }
        return r;
    }();
    return lib;
}

} // namespace vjjjj::engine::detail
