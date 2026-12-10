#include "vjjjj/engine/flash_guard.hpp"

#include "vjjjj/core/log.hpp"
#include "vjjjj/engine/shader_library.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace vjjjj::engine {

namespace {
float half_to_float(std::uint16_t h) {
    const std::uint32_t sign = (h & 0x8000u) << 16;
    std::uint32_t exp = (h >> 10) & 0x1F;
    std::uint32_t mant = h & 0x3FF;
    std::uint32_t bits;
    if (exp == 0) {
        if (mant == 0) {
            bits = sign;
        } else { // subnormal
            exp = 127 - 15 + 1;
            while ((mant & 0x400) == 0) {
                mant <<= 1;
                --exp;
            }
            mant &= 0x3FF;
            bits = sign | (exp << 23) | (mant << 13);
        }
    } else if (exp == 31) {
        bits = sign | 0x7F800000u | (mant << 13);
    } else {
        bits = sign | ((exp + 127 - 15) << 23) | (mant << 13);
    }
    float f;
    std::memcpy(&f, &bits, sizeof(f));
    return f;
}
} // namespace

void FlashCounter::add(double time, float luma) {
    if (extreme_ < 0.0f) {
        extreme_ = luma;
        return;
    }
    // extend the current swing, or register a reversal of at least `threshold`
    if (dir_ > 0 && luma > extreme_) {
        extreme_ = luma;
        return;
    }
    if (dir_ < 0 && luma < extreme_) {
        extreme_ = luma;
        return;
    }
    const float d = luma - extreme_;
    const int now_dir = d >= threshold_ ? 1 : d <= -threshold_ ? -1 : 0;
    if (now_dir != 0 && now_dir != dir_) {
        transitions_[count_ % transitions_.size()] = time;
        ++count_;
        dir_ = now_dir;
        extreme_ = luma;
    }
}

float FlashCounter::flashes_per_second(double now) const {
    int n = 0;
    const std::uint32_t avail = std::min<std::uint32_t>(count_, static_cast<std::uint32_t>(transitions_.size()));
    for (std::uint32_t i = 0; i < avail; ++i) {
        const double t = transitions_[(count_ - 1 - i) % transitions_.size()];
        if (now - t > 1.0) break;
        ++n;
    }
    return static_cast<float>(n) * 0.5f;
}

void FlashCounter::reset() {
    extreme_ = -1.0f;
    dir_ = 0;
    count_ = 0;
}

FlashGuard::FlashGuard(GpuContext& gpu, ShaderLibrary& shaders, std::filesystem::path probe_shader, std::filesystem::path limit_shader)
    : gpu_(gpu), shaders_(shaders), probe_shader_(std::move(probe_shader)), limit_shader_(std::move(limit_shader)) {
    pitch_ = (kProbe * 8 + 255) & ~255u; // RGBA16F row, aligned
    D3D12_HEAP_PROPERTIES hp{.Type = D3D12_HEAP_TYPE_READBACK};
    D3D12_RESOURCE_DESC bd{};
    bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    bd.Width = static_cast<UINT64>(pitch_) * kProbe;
    bd.Height = bd.DepthOrArraySize = bd.MipLevels = 1;
    bd.SampleDesc.Count = 1;
    bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    for (Slot& s : slots_) {
        if (FAILED(gpu_.device().d3d()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                                IID_PPV_ARGS(&s.buffer)))) {
            VJ_LOG_WARN("flash guard: readback buffer creation failed; analysis disabled");
            s.buffer.Reset();
        }
    }
}

FlashGuard::~FlashGuard() {
    gpu_.destroy(probe_);
    for (Texture& t : limited_) gpu_.destroy(t);
}

void FlashGuard::read_back(std::uint64_t frame) {
    for (Slot& s : slots_) {
        if (!s.pending || !s.buffer || frame < s.frame + kSlots - 1) continue;
        void* p = nullptr;
        const D3D12_RANGE range{0, static_cast<SIZE_T>(pitch_) * kProbe};
        if (FAILED(s.buffer->Map(0, &range, &p))) continue;
        double sum = 0.0;
        for (int y = 0; y < kProbe; ++y) {
            const auto* row = reinterpret_cast<const std::uint16_t*>(static_cast<const std::uint8_t*>(p) + static_cast<std::size_t>(y) * pitch_);
            for (int x = 0; x < kProbe; ++x) sum += half_to_float(row[x * 4]); // the probe writes luminance to .r
        }
        const D3D12_RANGE none{0, 0};
        s.buffer->Unmap(0, &none);
        s.pending = false;
        const float luma = static_cast<float>(sum / (kProbe * kProbe));
        counter_.add(s.time, luma);
        state_.luma = luma;
        state_.flashes_per_second = counter_.flashes_per_second(s.time);
        state_.measured = true;
    }
}

void FlashGuard::measure(ID3D12GraphicsCommandList* cmd, Texture& out, Mode mode, double time, std::uint64_t frame) {
    if (mode == Mode::Off) {
        state_ = {};
        counter_.reset();
        for (Slot& s : slots_) s.pending = false;
        return;
    }
    read_back(frame);
    const ShaderLibrary::Entry& e = shaders_.get(probe_shader_);
    if (!e.pso || !out.valid()) return;
    Slot& slot = slots_[frame % kSlots];
    if (!slot.buffer || slot.pending) return;
    gpu_.ensure_target(probe_, kProbe, kProbe, kCanvasFormat, L"vjjjj.flash.probe");
    PassConstants c{};
    c.res[0] = c.res[1] = static_cast<float>(kProbe);
    c.res[2] = c.res[3] = 1.0f / static_cast<float>(kProbe);
    gpu_.transition(cmd, out, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    gpu_.transition(cmd, probe_, D3D12_RESOURCE_STATE_RENDER_TARGET);
    std::array<const Texture*, kTableSize> table{&out};
    gpu_.draw_fullscreen(cmd, e.pso.Get(), gpu_.rtv(probe_), kProbe, kProbe, gpu_.upload_constants(c), gpu_.bind_table(table));
    gpu_.transition(cmd, probe_, D3D12_RESOURCE_STATE_COPY_SOURCE);
    D3D12_TEXTURE_COPY_LOCATION dst{.pResource = slot.buffer.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
    dst.PlacedFootprint.Offset = 0;
    dst.PlacedFootprint.Footprint = {kCanvasFormat, kProbe, kProbe, 1, pitch_};
    D3D12_TEXTURE_COPY_LOCATION src{.pResource = probe_.res.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    src.SubresourceIndex = 0;
    cmd->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    slot.frame = frame;
    slot.time = time;
    slot.pending = true;
}

Texture& FlashGuard::limit(ID3D12GraphicsCommandList* cmd, Texture& out, Mode mode, float limit_hz, double delta) {
    if (mode != Mode::Limit || !out.valid()) {
        history_valid_ = false;
        state_.limiting = false;
        return out;
    }
    const ShaderLibrary::Entry& e = shaders_.get(limit_shader_);
    if (!e.pso) return out;
    // Engage while the source flashes faster than the limit; release after one calm second.
    clock_ += delta;
    if (state_.flashes_per_second > limit_hz) last_over_ = clock_;
    state_.limiting = clock_ - last_over_ < 1.0;
    Texture& prev = limited_[static_cast<std::size_t>(current_)];
    Texture& next = limited_[static_cast<std::size_t>(1 - current_)];
    gpu_.ensure_target(prev, out.width, out.height, kCanvasFormat, L"vjjjj.flash.limited");
    if (gpu_.ensure_target(next, out.width, out.height, kCanvasFormat, L"vjjjj.flash.limited")) history_valid_ = false;
    PassConstants c{};
    c.res[0] = static_cast<float>(out.width);
    c.res[1] = static_cast<float>(out.height);
    c.res[2] = 1.0f / static_cast<float>(out.width);
    c.res[3] = 1.0f / static_cast<float>(out.height);
    // Temporal average with tau = 3 / limit seconds: a full-swing square wave at the limit rate
    // keeps a ripple of about 1 / (4 * 3) < 0.1, the flash threshold (FX_LIBRARY.md §6).
    const double tau = 3.0 / std::max(static_cast<double>(limit_hz), 0.5);
    c.params[0] = state_.limiting && history_valid_ ? static_cast<float>(1.0 - std::exp(-delta / tau)) : 1.0f;
    gpu_.transition(cmd, out, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    gpu_.transition(cmd, prev, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    gpu_.transition(cmd, next, D3D12_RESOURCE_STATE_RENDER_TARGET);
    std::array<const Texture*, kTableSize> table{&out, &prev};
    gpu_.draw_fullscreen(cmd, e.pso.Get(), gpu_.rtv(next), out.width, out.height, gpu_.upload_constants(c), gpu_.bind_table(table));
    history_valid_ = true;
    current_ = 1 - current_;
    return next;
}

} // namespace vjjjj::engine
