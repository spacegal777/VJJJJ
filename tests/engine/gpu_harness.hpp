#pragma once
// One command list for the engine GPU tests, per backend: gpu_harness_d3d12.cpp and
// gpu_harness_metal.mm.

#include "vjjjj/engine/gpu_context.hpp"

#include <memory>

namespace vjjjj::test {

class CommandHarness {
public:
    explicit CommandHarness(rhi::Device& device);
    ~CommandHarness();
    CommandHarness(const CommandHarness&) = delete;
    CommandHarness& operator=(const CommandHarness&) = delete;

    // Starts recording; the list is valid until submit_and_wait().
    engine::CommandList* begin();
    // Executes what was recorded, waits until the GPU is idle and collects deferred releases.
    void submit_and_wait();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace vjjjj::test
