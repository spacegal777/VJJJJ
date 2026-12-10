#pragma once

namespace vjjjj::core {
[[noreturn]] void assert_fail(const char* expr, const char* message, const char* file, int line);
} // namespace vjjjj::core

// Always-on assertion for invariants whose violation would corrupt state.
#define VJ_ASSERT(cond, message)                                                    \
    do {                                                                            \
        if (!(cond)) [[unlikely]]                                                   \
            ::vjjjj::core::assert_fail(#cond, (message), __FILE__, __LINE__);       \
    } while (false)
