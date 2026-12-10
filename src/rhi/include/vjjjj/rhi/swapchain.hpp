#pragma once
// Presentable surface of a window, one backend per platform (ADR-049): swapchain_d3d12.hpp (DXGI
// flip model) and swapchain_metal.hpp (CAMetalLayer).

#if defined(_WIN32)
#include "vjjjj/rhi/swapchain_d3d12.hpp"
#elif defined(__APPLE__)
#include "vjjjj/rhi/swapchain_metal.hpp"
#else
#error "no GPU backend for this platform"
#endif
