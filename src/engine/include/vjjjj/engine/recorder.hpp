#pragma once

#include "vjjjj/engine/gpu_context.hpp"
#include "vjjjj/engine/shader_library.hpp"

#include <array>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace vjjjj::media {
class VideoEncoder;
}

namespace vjjjj::engine {

struct RecorderStatus {
    bool recording = false;
    std::string path;
    std::string codec;
    std::string error;
    double seconds = 0.0;
    std::uint64_t written = 0;
    std::uint64_t dropped = 0;
};

// Live output recording (M4). On the render thread it only records GPU work: convert the canvas to
// RGBA8, copy into a readback slot, hand the slot to the encoder thread with the frame's fence.
// Frames are sampled at the project fps from engine time, independent of the display refresh rate.
class Recorder {
public:
    Recorder(GpuContext& gpu, ShaderLibrary& shaders, std::filesystem::path present_shader);
    ~Recorder();

    void start(const std::string& path, std::uint32_t width, std::uint32_t height, int fps, double engine_time);
    void stop();
    void capture(ID3D12GraphicsCommandList* cmd, Texture& canvas, double engine_time);
    [[nodiscard]] RecorderStatus status() const;

private:
    struct Session;
    void collect();

    GpuContext& gpu_;
    ShaderLibrary& shaders_;
    std::filesystem::path present_shader_;
    std::unique_ptr<Session> active_;
    std::vector<std::unique_ptr<Session>> finishing_;
    std::string last_error_;
    std::string last_path_;
};

} // namespace vjjjj::engine
