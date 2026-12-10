#include "vjjjj/engine/recorder.hpp"

#include "vjjjj/core/log.hpp"
#include "vjjjj/media/video_encoder.hpp"

#include <algorithm>
#include <cmath>

namespace vjjjj::engine {

struct Recorder::Session {
    std::unique_ptr<media::VideoEncoder> encoder;
    Texture convert;
    std::array<ComPtr<ID3D12Resource>, media::VideoEncoder::kSlots> readback{};
    std::uint32_t pitch = 0;
    std::uint32_t width = 0, height = 0;
    int fps = 60;
    double t0 = 0.0;
    std::int64_t last_index = -1;
    double seconds = 0.0;
};

Recorder::Recorder(GpuContext& gpu, ShaderLibrary& shaders, std::filesystem::path present_shader)
    : gpu_(gpu), shaders_(shaders), present_shader_(std::move(present_shader)) {}

Recorder::~Recorder() {
    stop();
    for (auto& s : finishing_) s->encoder.reset(); // joins: flushes the file (shutdown only)
    collect();
}

void Recorder::start(const std::string& path, std::uint32_t width, std::uint32_t height, int fps, double engine_time) {
    stop();
    auto s = std::make_unique<Session>();
    s->width = width & ~1u;
    s->height = height & ~1u;
    s->fps = std::max(1, fps);
    s->t0 = engine_time;
    s->pitch = (s->width * 4 + 255) & ~255u;
    s->convert = gpu_.create_target(s->width, s->height, DXGI_FORMAT_R8G8B8A8_UNORM, L"vjjjj.recorder.convert");

    D3D12_HEAP_PROPERTIES hp{.Type = D3D12_HEAP_TYPE_READBACK};
    D3D12_RESOURCE_DESC bd{};
    bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    bd.Width = static_cast<UINT64>(s->pitch) * s->height;
    bd.Height = 1;
    bd.DepthOrArraySize = 1;
    bd.MipLevels = 1;
    bd.SampleDesc.Count = 1;
    bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    std::array<const std::uint8_t*, media::VideoEncoder::kSlots> ptrs{};
    for (int i = 0; i < media::VideoEncoder::kSlots; ++i) {
        if (FAILED(gpu_.device().d3d()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST,
                                                                nullptr, IID_PPV_ARGS(&s->readback[i])))) {
            last_error_ = "cannot allocate readback buffers";
            gpu_.destroy(s->convert);
            return;
        }
        void* p = nullptr;
        s->readback[i]->Map(0, nullptr, &p); // readback memory stays mapped; encoder reads after the fence
        ptrs[i] = static_cast<const std::uint8_t*>(p);
    }
    media::EncoderConfig cfg;
    cfg.path = path;
    cfg.width = static_cast<int>(s->width);
    cfg.height = static_cast<int>(s->height);
    cfg.fps = s->fps;
    cfg.bitrate_kbps = static_cast<int>(std::clamp<double>(s->width * s->height * s->fps / 1000.0 * 0.3, 8000.0, 120000.0));
    s->encoder = std::make_unique<media::VideoEncoder>(cfg);
    rhi::Device* device = &gpu_.device();
    s->encoder->attach_buffers(ptrs, s->pitch, [device] { return device->completed_value(); });
    last_error_.clear();
    last_path_ = path;
    active_ = std::move(s);
}

void Recorder::stop() {
    if (!active_) return;
    active_->encoder->request_stop();
    finishing_.push_back(std::move(active_));
}

void Recorder::collect() {
    std::erase_if(finishing_, [this](std::unique_ptr<Session>& s) {
        if (s->encoder && !s->encoder->finished()) return false;
        if (s->encoder && s->encoder->state() == media::VideoEncoder::State::Failed) last_error_ = s->encoder->error();
        s->encoder.reset();
        gpu_.destroy(s->convert);
        for (auto& r : s->readback) gpu_.device().defer_release(r);
        return true;
    });
}

void Recorder::capture(ID3D12GraphicsCommandList* cmd, Texture& canvas, double engine_time) {
    collect();
    if (!active_) return;
    Session& s = *active_;
    if (s.encoder->state() == media::VideoEncoder::State::Failed) {
        last_error_ = s.encoder->error();
        stop();
        return;
    }
    s.seconds = engine_time - s.t0;
    const auto index = static_cast<std::int64_t>(std::floor(s.seconds * s.fps));
    if (index <= s.last_index) return; // display refresh is faster than the recording rate
    const ShaderLibrary::Entry& present = shaders_.get(present_shader_);
    if (!present.pso) return;
    const int slot = s.encoder->acquire_slot();
    if (slot < 0) return; // encoder busy or still opening: dropped (counted by the encoder)
    s.last_index = index;

    PassConstants c{};
    c.res[0] = static_cast<float>(s.width);
    c.res[1] = static_cast<float>(s.height);
    c.res[2] = 1.0f / static_cast<float>(s.width);
    c.res[3] = 1.0f / static_cast<float>(s.height);
    c.params[0] = 0.0f; // letterbox off: canvas and recording have the same size
    gpu_.transition(cmd, canvas, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    gpu_.transition(cmd, s.convert, D3D12_RESOURCE_STATE_RENDER_TARGET);
    std::array<const Texture*, kTableSize> table{&canvas};
    gpu_.draw_fullscreen(cmd, present.pso.Get(), gpu_.rtv(s.convert), s.width, s.height, gpu_.upload_constants(c), gpu_.bind_table(table));

    gpu_.transition(cmd, s.convert, D3D12_RESOURCE_STATE_COPY_SOURCE);
    D3D12_TEXTURE_COPY_LOCATION dst{.pResource = s.readback[slot].Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
    dst.PlacedFootprint.Offset = 0;
    dst.PlacedFootprint.Footprint = {DXGI_FORMAT_R8G8B8A8_UNORM, s.width, s.height, 1, s.pitch};
    D3D12_TEXTURE_COPY_LOCATION src{.pResource = s.convert.res.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    src.SubresourceIndex = 0;
    cmd->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    s.encoder->submit(slot, index, gpu_.device().next_signal_value());
}

RecorderStatus Recorder::status() const {
    RecorderStatus st;
    st.path = last_path_;
    st.error = last_error_;
    if (active_) {
        st.recording = true;
        st.seconds = active_->seconds;
        st.written = active_->encoder->frames_written();
        st.dropped = active_->encoder->frames_dropped();
        if (active_->encoder->state() == media::VideoEncoder::State::Running) st.codec = active_->encoder->codec_name();
        else st.codec = "starting...";
    } else if (!finishing_.empty()) {
        st.codec = "finishing file...";
    }
    return st;
}

} // namespace vjjjj::engine
