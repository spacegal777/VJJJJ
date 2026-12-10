#pragma once

#include "vjjjj/rhi/device.hpp"

#include <cstdint>
#include <expected>
#include <string>

namespace vjjjj::rhi {

// Measures GPU time of one span per in-flight frame slot using timestamp queries.
// Results for a slot are valid once the fence of the frame that used the slot has completed.
// Per-pass scopes come with the render graph in M1.
class GpuTimer {
public:
    static constexpr std::uint32_t kMaxSlots = 4;

    [[nodiscard]] std::expected<void, std::string> init(Device& device, std::uint32_t slots);

    void begin(ID3D12GraphicsCommandList* cmd, std::uint32_t slot);
    void end(ID3D12GraphicsCommandList* cmd, std::uint32_t slot); // also resolves

    // GPU milliseconds for the slot's last completed frame; negative if not available yet.
    [[nodiscard]] double read_ms(std::uint32_t slot);

private:
    ComPtr<ID3D12QueryHeap> heap_;
    ComPtr<ID3D12Resource> readback_;
    const std::uint64_t* mapped_ = nullptr;
    double ticks_to_ms_ = 0.0;
    std::uint32_t slots_ = 0;
    bool written_[kMaxSlots] = {};
};

} // namespace vjjjj::rhi
