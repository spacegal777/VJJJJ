#pragma once
// Metal device. Include "vjjjj/rhi/device.hpp", not this file.
//
// Same fence model as the D3D12 device: every committed command buffer gets the next fence value,
// and completed_value() is the highest value whose command buffer has finished on the GPU.

#include "vjjjj/rhi/objc_ref.hpp"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <expected>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace vjjjj::rhi {

// What GPU work is recorded into: one command buffer per frame (id<MTLCommandBuffer>); passes open
// their own encoders on it.
struct CommandList {
    ObjRef buffer;
};

struct DeviceDesc {
    // Metal API validation. It is switched on by the environment variable MTL_DEBUG_LAYER=1, which
    // must be set before the process starts; a device created with debug_layer while the variable
    // is not set logs that validation is off.
    bool debug_layer = true;
    bool gpu_validation = false; // MTL_SHADER_VALIDATION=1, also from the environment
    bool use_warp = false;       // Windows only (WARP); ignored on macOS
};

// Owns the MTLDevice, its command queue, the fence counter and deferred release.
class Device {
public:
    [[nodiscard]] static std::expected<std::unique_ptr<Device>, std::string> create(const DeviceDesc& desc);
    ~Device();

    Device(const Device&) = delete;
    Device& operator=(const Device&) = delete;

    [[nodiscard]] const ObjRef& mtl_device() const { return device_; } // id<MTLDevice>
    [[nodiscard]] const ObjRef& queue() const { return queue_; }       // id<MTLCommandQueue>
    [[nodiscard]] const std::string& adapter_name() const { return adapter_name_; }
    [[nodiscard]] bool tearing_supported() const { return false; }
    [[nodiscard]] bool validation_active() const { return validation_active_; }

    // A new command buffer (id<MTLCommandBuffer>) on the queue. Render thread.
    [[nodiscard]] ObjRef new_command_buffer();
    // Commits `command_buffer`; it completes at the returned fence value (= next_signal_value()
    // before the call). Render thread.
    std::uint64_t commit(const ObjRef& command_buffer);

    // Fence values (render thread, except completed_value which any thread may read).
    std::uint64_t signal(); // commits an empty command buffer
    void wait_cpu(std::uint64_t fence_value);
    [[nodiscard]] std::uint64_t completed_value() const { return state_->completed.load(std::memory_order_acquire); }
    [[nodiscard]] std::uint64_t next_signal_value() const { return next_fence_value_; }
    void wait_idle();

    // Command buffers that ended with an error (counted always) and, with MTL_DEBUG_LAYER=1,
    // what the Metal validation layer reports through them. Validation failures inside the API
    // calls themselves abort the process (the layer's default), which fails tests loudly.
    [[nodiscard]] std::uint32_t validation_errors() const { return state_->errors.load(); }
    [[nodiscard]] std::uint32_t validation_warnings() const { return 0; }

    // Keep `object` alive until the GPU has passed the last submitted fence value. Render thread.
    template <class T>
    void defer_release(T object) {
        deferred_.emplace_back(next_fence_value_, std::make_shared<T>(std::move(object)));
    }
    // Releases objects whose fence has completed. Render thread.
    void collect_garbage();

private:
    Device() = default;

    // Shared with the command-buffer completion handlers (Metal threads).
    struct State {
        std::atomic<std::uint64_t> completed{0};
        std::atomic<std::uint32_t> errors{0};
        std::mutex mutex;
        std::condition_variable cv;
    };

    ObjRef device_;
    ObjRef queue_;
    std::shared_ptr<State> state_ = std::make_shared<State>();
    std::uint64_t next_fence_value_ = 1;
    std::vector<std::pair<std::uint64_t, std::shared_ptr<void>>> deferred_;
    std::string adapter_name_;
    bool validation_active_ = false;
};

} // namespace vjjjj::rhi
