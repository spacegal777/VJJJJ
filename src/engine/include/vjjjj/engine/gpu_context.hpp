#pragma once
// GpuContext: render-thread GPU state shared by all passes (REALTIME_ENGINE.md §4).
//
// One backend per platform (ADR-049): gpu_context_d3d12.hpp (Windows) and gpu_context_metal.hpp
// (macOS) declare the same types and the same backend-neutral API, which is all that
// GraphRuntime and FlashGuard use:
//
//   CommandList, TextureFormat, Pipeline, kCanvasFormat / kRgba8Format / kBgra8Format,
//   Texture, StructuredBuffer, DepthTarget, UploadBuffer, ReadbackBuffer, TextureTable,
//   PassConstants, Access (what a resource is used for next; a no-op on Metal),
//   GpuContext::init / device / create_* / destroy / ensure_target / black / begin_frame /
//   use / clear / clear_depth / draw_fullscreen / draw_fullscreen_rect / draw_instanced /
//   dispatch / copy_to_texture / copy_to_readback / map / unmap / passes_this_frame.
//
// Each backend may add platform-only members (D3D12 descriptors for the ImGui shell, ...).

#if defined(_WIN32)
#include "vjjjj/engine/gpu_context_d3d12.hpp"
#elif defined(__APPLE__)
#include "vjjjj/engine/gpu_context_metal.hpp"
#else
#error "no GPU backend for this platform"
#endif
