#pragma once

#include "vjjjj/core/mpmc_queue.hpp"

#include <cstdint>

namespace vjjjj::shell {

// Input forwarded from the window (UI) thread to the render thread, where the dev GUI's
// ImGui context lives. The ImGui Win32 backend is deliberately not used: it assumes the window
// and ImGui share a thread (GetKeyState, SetCursor, TrackMouseEvent are per-thread).
struct InputEvent {
    enum class Type : std::uint8_t { MousePos, MouseButton, MouseWheel, Key, Char, Focus };
    Type type = Type::MousePos;
    std::int32_t a = 0; // x | button | ImGuiKey | codepoint | focused
    std::int32_t b = 0; // y | down   | down
    float f = 0.0f;     // wheel delta
};

using InputQueue = core::MpmcQueue<InputEvent, 1024>;

} // namespace vjjjj::shell
