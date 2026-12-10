#include "gpu_harness.hpp"

#include <catch2/catch_test_macros.hpp>

#import <Metal/Metal.h>

namespace vjjjj::test {

struct CommandHarness::Impl {
    rhi::Device* device = nullptr;
    engine::CommandList cmd;
};

CommandHarness::CommandHarness(rhi::Device& device) : impl_(std::make_unique<Impl>()) {
    impl_->device = &device;
}

CommandHarness::~CommandHarness() = default;

engine::CommandList* CommandHarness::begin() {
    impl_->cmd.buffer = impl_->device->new_command_buffer();
    REQUIRE(impl_->cmd.buffer);
    return &impl_->cmd;
}

void CommandHarness::submit_and_wait() {
    const rhi::ObjRef buffer = impl_->cmd.buffer;
    impl_->device->wait_cpu(impl_->device->commit(buffer));
    id<MTLCommandBuffer> cb = (__bridge id<MTLCommandBuffer>)buffer.get();
    if (cb.status == MTLCommandBufferStatusError) FAIL("command buffer failed: " << cb.error.localizedDescription.UTF8String);
    impl_->cmd.buffer.reset();
    impl_->device->collect_garbage();
}

} // namespace vjjjj::test
