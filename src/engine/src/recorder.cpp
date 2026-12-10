#include "vjjjj/engine/recorder.hpp"

#include "vjjjj/core/log.hpp"
#include "vjjjj/media/video_encoder.hpp"

#include <algorithm>
#include <cmath>

namespace vjjjj::engine {

struct Recorder::Session {
    std::unique_ptr<media::VideoEncoder> encoder;
    Texture convert;
    std::array<ReadbackBuffer, media::VideoEncoder::kSlots> readback{};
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
    s->convert = gpu_.create_target(s->width, s->height, kRgba8Format, L"vjjjj.recorder.convert");

    std::array<const std::uint8_t*, media::VideoEncoder::kSlots> ptrs{};
    for (int i = 0; i < media::VideoEncoder::kSlots; ++i) {
        s->readback[i] = gpu_.create_readback(s->width, s->height, kRgba8Format, L"vjjjj.recorder.readback");
        // Readback memory stays mapped; the encoder reads a slot after the fence of its frame.
        ptrs[i] = s->readback[i].valid() ? gpu_.map(s->readback[i]) : nullptr;
        if (!ptrs[i]) {
            last_error_ = "cannot allocate readback buffers";
            for (auto& r : s->readback) gpu_.destroy(r);
            gpu_.destroy(s->convert);
            return;
        }
    }
    s->pitch = s->readback[0].pitch;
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
        for (auto& r : s->readback) gpu_.destroy(r);
        return true;
    });
}

void Recorder::capture(CommandList* cmd, Texture& canvas, double engine_time) {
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
    gpu_.use(cmd, canvas, Access::PixelRead);
    gpu_.use(cmd, s.convert, Access::RenderTarget);
    const TextureTable table{&canvas};
    gpu_.draw_fullscreen(cmd, present.pso, s.convert, c, table);
    gpu_.use(cmd, s.convert, Access::CopySource);
    gpu_.copy_to_readback(cmd, s.convert, s.readback[slot]);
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
