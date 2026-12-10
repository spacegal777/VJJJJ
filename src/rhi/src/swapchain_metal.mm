// CAMetalLayer swapchain: drawables are acquired on the render thread and presented with the
// frame's command buffer.
#include "vjjjj/rhi/swapchain.hpp"

#import <CoreGraphics/CoreGraphics.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>

namespace vjjjj::rhi {

std::expected<std::unique_ptr<Swapchain>, std::string> Swapchain::create(Device& device, const SwapchainDesc& desc) {
    CAMetalLayer* layer = (__bridge CAMetalLayer*)desc.layer;
    if (!layer) return std::unexpected(std::string("no CAMetalLayer"));
    std::unique_ptr<Swapchain> sc(new Swapchain());
    layer.device = (__bridge id<MTLDevice>)device.mtl_device().get();
    layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
    layer.framebufferOnly = YES;
    layer.maximumDrawableCount = desc.buffer_count >= 3 ? 3 : 2;
    layer.displaySyncEnabled = YES;
    layer.allowsNextDrawableTimeout = YES;
    sc->layer_ = ObjRef::adopt((__bridge_retained void*)layer);
    sc->resize(desc.width, desc.height);
    return sc;
}

Swapchain::~Swapchain() = default;

bool Swapchain::acquire() {
    @autoreleasepool {
        CAMetalLayer* layer = (__bridge CAMetalLayer*)layer_.get();
        id<CAMetalDrawable> d = [layer nextDrawable];
        if (!d) {
            drawable_.reset();
            texture_.reset();
            return false;
        }
        drawable_ = ObjRef::adopt((__bridge_retained void*)d);
        texture_ = ObjRef::adopt((__bridge_retained void*)d.texture);
        return true;
    }
}

void Swapchain::present(CommandList& cmd) {
    if (!drawable_) return;
    id<MTLCommandBuffer> cb = (__bridge id<MTLCommandBuffer>)cmd.buffer.get();
    [cb presentDrawable:(__bridge id<CAMetalDrawable>)drawable_.get()];
    drawable_.reset();
    texture_.reset();
}

void Swapchain::resize(std::uint32_t width, std::uint32_t height) {
    if (width == 0 || height == 0) return;
    CAMetalLayer* layer = (__bridge CAMetalLayer*)layer_.get();
    layer.drawableSize = CGSizeMake(width, height);
    width_ = width;
    height_ = height;
}

void Swapchain::set_vsync(bool vsync) {
    ((__bridge CAMetalLayer*)layer_.get()).displaySyncEnabled = vsync ? YES : NO;
}

double Swapchain::refresh_period_ms() const {
    CGDisplayModeRef mode = CGDisplayCopyDisplayMode(CGMainDisplayID());
    if (!mode) return 0.0;
    const double hz = CGDisplayModeGetRefreshRate(mode);
    CGDisplayModeRelease(mode);
    return hz > 1.0 ? 1000.0 / hz : 0.0;
}

} // namespace vjjjj::rhi
