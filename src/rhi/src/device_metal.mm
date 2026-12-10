// Metal device: MTLDevice, one command queue, fence values from command-buffer completion.
#include "vjjjj/rhi/device.hpp"

#include "vjjjj/core/log.hpp"
#include "vjjjj/core/platform.hpp"

#import <Metal/Metal.h>

#include <algorithm>

namespace vjjjj::rhi {

std::expected<std::unique_ptr<Device>, std::string> Device::create(const DeviceDesc& desc) {
    std::unique_ptr<Device> dev(new Device());
    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    if (!device) return std::unexpected(std::string("no Metal device"));
    id<MTLCommandQueue> queue = [device newCommandQueueWithMaxCommandBufferCount:64];
    if (!queue) return std::unexpected(std::string("cannot create a Metal command queue"));
    queue.label = @"vjjjj.queue";
    dev->device_ = ObjRef::adopt((__bridge_retained void*)device);
    dev->queue_ = ObjRef::adopt((__bridge_retained void*)queue);
    dev->adapter_name_ = device.name.UTF8String ? device.name.UTF8String : "Metal";
    dev->validation_active_ = core::platform::env_path("MTL_DEBUG_LAYER") == "1";
    if (desc.debug_layer && !dev->validation_active_) {
        VJ_LOG_WARN("Metal validation is off: set MTL_DEBUG_LAYER=1 before starting the program to enable it");
    }
    VJ_LOG_INFO("Metal device: {} (validation {})", dev->adapter_name_, dev->validation_active_ ? "on" : "off");
    return dev;
}

Device::~Device() {
    if (queue_) wait_idle();
    deferred_.clear();
}

ObjRef Device::new_command_buffer() {
    id<MTLCommandQueue> queue = (__bridge id<MTLCommandQueue>)queue_.get();
    MTLCommandBufferDescriptor* d = [MTLCommandBufferDescriptor new];
    if (validation_active_) d.errorOptions = MTLCommandBufferErrorOptionEncoderExecutionStatus;
    id<MTLCommandBuffer> cb = [queue commandBufferWithDescriptor:d];
    return ObjRef::adopt((__bridge_retained void*)cb);
}

std::uint64_t Device::commit(const ObjRef& command_buffer) {
    id<MTLCommandBuffer> cb = (__bridge id<MTLCommandBuffer>)command_buffer.get();
    const std::uint64_t value = next_fence_value_++;
    std::shared_ptr<State> state = state_;
    [cb addCompletedHandler:^(id<MTLCommandBuffer> done) {
        if (done.status == MTLCommandBufferStatusError) {
            state->errors.fetch_add(1, std::memory_order_relaxed);
            VJ_LOG_ERROR("Metal command buffer failed: {}", done.error ? done.error.localizedDescription.UTF8String : "unknown error");
        }
        {
            std::scoped_lock lock(state->mutex);
            // Command buffers on one queue complete in order; max() keeps the value monotonic
            // even if handlers run out of order.
            std::uint64_t cur = state->completed.load(std::memory_order_relaxed);
            state->completed.store(std::max(cur, value), std::memory_order_release);
        }
        state->cv.notify_all();
    }];
    [cb commit];
    return value;
}

std::uint64_t Device::signal() {
    ObjRef cb = new_command_buffer();
    return commit(cb);
}

void Device::wait_cpu(std::uint64_t fence_value) {
    if (completed_value() >= fence_value) return;
    std::unique_lock lock(state_->mutex);
    state_->cv.wait(lock, [&] { return state_->completed.load(std::memory_order_acquire) >= fence_value; });
}

void Device::wait_idle() {
    wait_cpu(signal());
}

void Device::collect_garbage() {
    if (deferred_.empty()) return;
    const std::uint64_t done = completed_value();
    std::erase_if(deferred_, [done](const auto& entry) { return entry.first <= done; });
}

} // namespace vjjjj::rhi
