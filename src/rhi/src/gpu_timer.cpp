#include "vjjjj/rhi/gpu_timer.hpp"

namespace vjjjj::rhi {

std::expected<void, std::string> GpuTimer::init(Device& device, std::uint32_t slots) {
    if (slots == 0 || slots > kMaxSlots) {
        return std::unexpected("GpuTimer slots must be 1..4");
    }
    slots_ = slots;

    D3D12_QUERY_HEAP_DESC qd{};
    qd.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
    qd.Count = slots * 2;
    if (HRESULT hr = device.d3d()->CreateQueryHeap(&qd, IID_PPV_ARGS(&heap_)); FAILED(hr)) {
        return std::unexpected("CreateQueryHeap failed: " + hresult_to_string(hr));
    }

    D3D12_HEAP_PROPERTIES hp{};
    hp.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC rd{};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    rd.Width = sizeof(std::uint64_t) * qd.Count;
    rd.Height = 1;
    rd.DepthOrArraySize = 1;
    rd.MipLevels = 1;
    rd.SampleDesc.Count = 1;
    rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (HRESULT hr = device.d3d()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COPY_DEST,
                                                           nullptr, IID_PPV_ARGS(&readback_));
        FAILED(hr)) {
        return std::unexpected("CreateCommittedResource(timestamp readback) failed: " + hresult_to_string(hr));
    }
    // Readback heaps may stay persistently mapped; we only read ranges whose fence has completed.
    void* p = nullptr;
    if (HRESULT hr = readback_->Map(0, nullptr, &p); FAILED(hr)) {
        return std::unexpected("Map(timestamp readback) failed: " + hresult_to_string(hr));
    }
    mapped_ = static_cast<const std::uint64_t*>(p);

    UINT64 freq = 0;
    if (HRESULT hr = device.direct_queue()->GetTimestampFrequency(&freq); FAILED(hr) || freq == 0) {
        return std::unexpected("GetTimestampFrequency failed");
    }
    ticks_to_ms_ = 1000.0 / static_cast<double>(freq);
    return {};
}

void GpuTimer::begin(ID3D12GraphicsCommandList* cmd, std::uint32_t slot) {
    cmd->EndQuery(heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, slot * 2);
}

void GpuTimer::end(ID3D12GraphicsCommandList* cmd, std::uint32_t slot) {
    cmd->EndQuery(heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, slot * 2 + 1);
    cmd->ResolveQueryData(heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, slot * 2, 2, readback_.Get(),
                          sizeof(std::uint64_t) * slot * 2);
    written_[slot] = true;
}

double GpuTimer::read_ms(std::uint32_t slot) {
    if (slot >= slots_ || !written_[slot]) {
        return -1.0;
    }
    const std::uint64_t t0 = mapped_[slot * 2];
    const std::uint64_t t1 = mapped_[slot * 2 + 1];
    if (t1 < t0) {
        return -1.0;
    }
    return static_cast<double>(t1 - t0) * ticks_to_ms_;
}

} // namespace vjjjj::rhi
