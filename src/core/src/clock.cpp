#include "vjjjj/core/clock.hpp"

#include <windows.h>

namespace vjjjj::core {

std::int64_t qpc_now() {
    LARGE_INTEGER v;
    QueryPerformanceCounter(&v);
    return v.QuadPart;
}

std::int64_t qpc_frequency() {
    static const std::int64_t freq = [] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return f.QuadPart;
    }();
    return freq;
}

} // namespace vjjjj::core
