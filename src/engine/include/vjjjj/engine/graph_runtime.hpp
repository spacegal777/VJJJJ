#pragma once

#include "vjjjj/doc/history.hpp"
#include "vjjjj/engine/gpu_context.hpp"
#include "vjjjj/engine/shader_library.hpp"
#include "vjjjj/graph/planner.hpp"
#include "vjjjj/graph/registry.hpp"

#include <array>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace vjjjj::control {
class Modulation;
struct AudioFeatures;
struct TimelinePlayback;
class CuePlayer;
class CueFlash;
} // namespace vjjjj::control
namespace vjjjj::media {
class VideoDecoder;
}

namespace vjjjj::engine {

// On/off amount of an effect (ADR-045): not a shader parameter. Every shader node with an input
// has it (1 = on); mappings (keys) drive it. 0 skips the effect, between 0 and 1 crossfades its
// output with its input.
inline constexpr const char* kEffectOnKey = "_on";

struct FrameInputs {
    double time = 0.0;
    double delta = 0.0;
    double beats = 0.0;
    float bpm = 120.0f;
    std::uint64_t frame = 0;
    const control::AudioFeatures* audio = nullptr;
    const control::Modulation* modulation = nullptr;
    const control::TimelinePlayback* timeline = nullptr;
    control::CuePlayer* cues = nullptr; // cue fades (applied before the timeline)
    const control::CueFlash* flash = nullptr; // momentary cues, applied after the cue fades (ADR-044)
};

// Live state of one node: GPU targets, persistent state (feedback), media decoder.
struct NodeRuntime {
    doc::ObjectId id;
    std::string type;
    graph::NodeKind kind = graph::NodeKind::Shader;
    Texture out;
    Texture prev;               // feedback: previous frame's output
    Texture pass_tmp[2];        // multi-pass intermediates
    Texture wet;                // effect partly on: its output crossfaded with its input (ADR-045)
    Texture state;              // simulation state (ShaderMeta::state, ADR-046); `prev` is its ping-pong partner
    double state_accum = 0.0;   // fractional simulation steps carried to the next frame
    StructuredBuffer particles; // "particles" pipeline state (persists across edits); "compute2d" scratch
    Texture history;            // history ring atlas (ShaderMeta::history frames of input 0)
    int history_head = -1;      // atlas slot of the newest frame
    int history_filled = 0;     // frames written since the ring was (re)created
    std::int64_t history_tick = -1; // last 1/60 s engine-time tick that was recorded
    DepthTarget depth;          // "mesh" pipeline
    const Texture* result = nullptr; // what consumers sample this frame (may forward an input)
    std::vector<doc::ObjectId> inputs;
    std::string error;          // shown in the editor
    bool shader_pending = false;
    doc::ParamMap resolved;     // effective parameter values this frame (after modulation)
    struct Phase {
        std::string key;
        double seconds = 0.0; // integral of the value over engine seconds
        double beats = 0.0;   // ... over beats
    };
    std::vector<Phase> phases;  // "integrate" parameters (persist across edits)

    // Video
    struct Video;
    std::unique_ptr<Video> video;
    struct TextState;
    std::unique_ptr<TextState> text;
    struct Deck;
    std::unique_ptr<Deck> deck;
    // Clip deck state for the UI (read-only): playing clip, incoming clip, transition progress.
    bool skipped = false; // last frame: idle effect passed its input through (identity values)
    int deck_playing = -1;
    int deck_pending = -1;
    float deck_progress = 0.0f;
    double deck_position = 0.0; // seconds into the playing clip
    ~NodeRuntime();
    NodeRuntime() = default;
    NodeRuntime(NodeRuntime&&) noexcept = default;
    NodeRuntime& operator=(NodeRuntime&&) noexcept = default;
};

struct VideoStatus {
    bool active = false;
    std::string state;
    int width = 0, height = 0;
    double fps = 0, duration = 0, position = 0;
    std::uint64_t decoded = 0, skipped = 0;
    std::string codec;
};

// Executes the visual graph (VISUAL_GRAPH.md). Owned by the render thread. A new document
// snapshot with a different structure_version re-plans; value changes only re-resolve parameters.
class GraphRuntime {
public:
    // Accumulates "integrate" parameters (graph::ParamDef::integrate) into resolved[key].v[1..2].
    static void integrate_phases(std::vector<NodeRuntime::Phase>& phases, doc::ParamMap& resolved, const graph::ShaderMeta& meta,
                                 const FrameInputs& in);
    GraphRuntime(GpuContext& gpu, ShaderLibrary& shaders, const graph::NodeRegistry& registry);
    ~GraphRuntime();

    void update(const doc::Document& d, const std::vector<doc::ObjectId>& preview_roots);
    void execute(ID3D12GraphicsCommandList* cmd, const doc::Document& d, const FrameInputs& in);

    // Output texture of the program (black if nothing is connected). Valid after execute().
    [[nodiscard]] Texture& output();
    [[nodiscard]] const Texture* node_result(doc::ObjectId id) const;
    [[nodiscard]] const NodeRuntime* node(doc::ObjectId id) const;
    [[nodiscard]] const graph::Plan& plan() const { return plan_; }
    [[nodiscard]] VideoStatus video_status(doc::ObjectId id) const;
    // Shader backing a node (built-in or user file), or nullptr (video/output/no file chosen).
    [[nodiscard]] const ShaderLibrary::Entry* shader_entry(const doc::Document& d, const doc::Node& n);
    [[nodiscard]] std::filesystem::path shader_path_for(const doc::Document& d, const doc::Node& n);

private:
    void run_shader_node(ID3D12GraphicsCommandList* cmd, const doc::Document& d, NodeRuntime& rt, const doc::Node& n,
                         const FrameInputs& in);
    void run_video_node(ID3D12GraphicsCommandList* cmd, const doc::Document& d, NodeRuntime& rt, const doc::Node& n,
                        const FrameInputs& in);
    void fill_constants(PassConstants& c, const NodeRuntime& rt, const graph::ShaderMeta& meta, const FrameInputs& in,
                        std::uint32_t w, std::uint32_t h) const;
    void run_particles(ID3D12GraphicsCommandList* cmd, NodeRuntime& rt, const ShaderLibrary::Entry& shader,
                       const std::array<const Texture*, graph::kMaxInputs>& inputs, const FrameInputs& in, std::uint32_t w,
                       std::uint32_t h);
    void run_mesh(ID3D12GraphicsCommandList* cmd, NodeRuntime& rt, const ShaderLibrary::Entry& shader,
                  const std::array<const Texture*, graph::kMaxInputs>& inputs, const FrameInputs& in, std::uint32_t w,
                  std::uint32_t h);
    void run_compute2d(ID3D12GraphicsCommandList* cmd, NodeRuntime& rt, const ShaderLibrary::Entry& shader,
                       const std::array<const Texture*, graph::kMaxInputs>& inputs, const FrameInputs& in, std::uint32_t w,
                       std::uint32_t h);
    void write_history(ID3D12GraphicsCommandList* cmd, NodeRuntime& rt, const graph::ShaderMeta& meta, const Texture* input,
                       const FrameInputs& in, std::uint32_t w, std::uint32_t h);
    void run_state(ID3D12GraphicsCommandList* cmd, NodeRuntime& rt, const ShaderLibrary::Entry& shader,
                   const std::array<const Texture*, graph::kMaxInputs>& inputs, const FrameInputs& in, std::uint32_t w, std::uint32_t h);
    void render_passes(ID3D12GraphicsCommandList* cmd, NodeRuntime& rt, const ShaderLibrary::Entry& shader,
                       const std::array<const Texture*, graph::kMaxInputs>& inputs, const FrameInputs& in, std::uint32_t w,
                       std::uint32_t h);
    void resolve_params(const doc::Node& n, const graph::ShaderMeta& meta, doc::ParamMap& out) const;
    void run_text_node(ID3D12GraphicsCommandList* cmd, const doc::Document& d, NodeRuntime& rt, const doc::Node& n,
                       const FrameInputs& in);
    void run_deck_node(ID3D12GraphicsCommandList* cmd, const doc::Document& d, NodeRuntime& rt, const doc::Node& n,
                       const FrameInputs& in);
    // Creates upload buffers once the decoder knows the frame size, then copies the newest frame
    // for v.position into v.frame. Returns false (and sets `error`) when the clip cannot play.
    bool pump_video(ID3D12GraphicsCommandList* cmd, NodeRuntime::Video& v, std::string& error);
    void retire_video(std::unique_ptr<NodeRuntime::Video> v);
    void retire_text(NodeRuntime& rt);
    void retire(NodeRuntime& rt);
    void collect_retired_videos();

    GpuContext& gpu_;
    ShaderLibrary& shaders_;
    const graph::NodeRegistry& registry_;
    std::unordered_map<doc::ObjectId, NodeRuntime> nodes_;
    graph::Plan plan_;
    std::uint64_t planned_structure_ = ~0ull;
    std::uint64_t planned_shader_changes_ = ~0ull;
    std::vector<doc::ObjectId> planned_roots_;
    const Texture* output_ = nullptr;
    std::vector<std::unique_ptr<NodeRuntime::Video>> retired_videos_;
    std::vector<std::string> empty_inputs_;
    std::vector<std::string> output_inputs_{"src"};
    graph::ShaderMeta video_meta_;
    std::filesystem::path video_fit_path_;
    std::filesystem::path deck_mix_path_;
    std::filesystem::path wet_mix_path_;
    void mix_wet(ID3D12GraphicsCommandList* cmd, NodeRuntime& rt, const Texture& dry, float amount, std::uint32_t w, std::uint32_t h);
    std::filesystem::path text_compose_path_;
    std::vector<std::unique_ptr<NodeRuntime::TextState>> retired_text_;
};

} // namespace vjjjj::engine
