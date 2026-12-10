#pragma once
// CAMetalLayer swapchain. Include "vjjjj/rhi/swapchain.hpp", not this file.

#include "vjjjj/rhi/device.hpp"

#include <cstdint>
#include <expected>
#include <memory>
#include <string>

namespace vjjjj::rhi {

struct SwapchainDesc {
    void* layer = nullptr; // CAMetalLayer* of the window's view (the view keeps it alive)
    std::uint32_t width = 0;  // drawable size in pixels
    std::uint32_t height = 0;
    std::uint32_t buffer_count = 3; // 2 or 3 drawables
    std::uint32_t max_frame_latency = 2;
};

// Back-buffer pixel format of every Metal swapchain (MTLPixelFormatBGRA8Unorm).
inline constexpr std::uint32_t kSwapchainFormat = 80;

// Drawables of one CAMetalLayer. All methods except creation are called from the render thread.
class Swapchain {
public:
    [[nodiscard]] static std::expected<std::unique_ptr<Swapchain>, std::string> create(Device& device, const SwapchainDesc& desc);
    ~Swapchain();

    Swapchain(const Swapchain&) = delete;
    Swapchain& operator=(const Swapchain&) = delete;

    // Waits for the next drawable (CAMetalLayer limits how many are in flight). Returns false if
    // none became available within the layer's timeout (about one second).
    bool acquire();
    // The acquired drawable's texture (id<MTLTexture>); empty before acquire().
    [[nodiscard]] const ObjRef& back_buffer() const { return texture_; }
    // Schedules presentation of the acquired drawable when `cmd` completes; call before commit.
    void present(CommandList& cmd);
    // Sets the drawable size (pixels). Takes effect for the next acquire().
    void resize(std::uint32_t width, std::uint32_t height);
    void set_vsync(bool vsync);

    [[nodiscard]] std::uint32_t width() const { return width_; }
    [[nodiscard]] std::uint32_t height() const { return height_; }
    [[nodiscard]] std::uint32_t format() const { return kSwapchainFormat; }
    // Refresh period of the display showing the layer (0 if unknown).
    [[nodiscard]] double refresh_period_ms() const;

private:
    Swapchain() = default;

    ObjRef layer_;    // CAMetalLayer
    ObjRef drawable_; // id<CAMetalDrawable>, between acquire() and present()
    ObjRef texture_;
    std::uint32_t width_ = 0;
    std::uint32_t height_ = 0;
};

} // namespace vjjjj::rhi
