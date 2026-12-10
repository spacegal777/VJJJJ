#pragma once
// The render thread (REALTIME_ENGINE.md §2), one backend per platform (ADR-049):
// render_loop_d3d12.hpp and render_loop_metal.hpp. Both declare FrameContext, RendererInit,
// IFrameRenderer, RenderLoopDesc, LoopExit and RenderLoop with the same members; only the
// back-buffer fields of FrameContext and the projector window handle differ.

#if defined(_WIN32)
#include "vjjjj/realtime/render_loop_d3d12.hpp"
#elif defined(__APPLE__)
#include "vjjjj/realtime/render_loop_metal.hpp"
#else
#error "no GPU backend for this platform"
#endif
