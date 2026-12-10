#include "gpu_harness.hpp"

#include <catch2/catch_test_macros.hpp>

namespace vjjjj::test {

struct CommandHarness::Impl {
    rhi::Device* device = nullptr;
    rhi::ComPtr<ID3D12CommandAllocator> alloc;
    rhi::ComPtr<ID3D12GraphicsCommandList> cmd;
};

CommandHarness::CommandHarness(rhi::Device& device) : impl_(std::make_unique<Impl>()) {
    impl_->device = &device;
    REQUIRE(SUCCEEDED(device.d3d()->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&impl_->alloc))));
    REQUIRE(SUCCEEDED(device.d3d()->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, impl_->alloc.Get(), nullptr,
                                                      IID_PPV_ARGS(&impl_->cmd))));
    impl_->cmd->Close();
}

CommandHarness::~CommandHarness() = default;

engine::CommandList* CommandHarness::begin() {
    impl_->alloc->Reset();
    impl_->cmd->Reset(impl_->alloc.Get(), nullptr);
    return impl_->cmd.Get();
}

void CommandHarness::submit_and_wait() {
    REQUIRE(SUCCEEDED(impl_->cmd->Close()));
    ID3D12CommandList* lists[] = {impl_->cmd.Get()};
    impl_->device->direct_queue()->ExecuteCommandLists(1, lists);
    impl_->device->wait_idle();
    impl_->device->collect_garbage();
}

} // namespace vjjjj::test
