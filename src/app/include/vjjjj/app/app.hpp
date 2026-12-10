#pragma once

#include "vjjjj/app/session.hpp"
#include "vjjjj/control/audio.hpp"
#include "vjjjj/control/cues.hpp"
#include "vjjjj/control/keys.hpp"
#include "vjjjj/control/sections.hpp"
#include "vjjjj/control/midi.hpp"
#include "vjjjj/control/modulation.hpp"
#include "vjjjj/control/osc.hpp"
#include "vjjjj/control/timeline.hpp"
#include "vjjjj/engine/flash_guard.hpp"
#include "vjjjj/engine/gpu_context.hpp"
#include "vjjjj/engine/graph_runtime.hpp"
#include "vjjjj/engine/recorder.hpp"
#include "vjjjj/engine/shader_library.hpp"
#include "vjjjj/media/music_player.hpp"
#include "vjjjj/media/thumbnails.hpp"
#include "vjjjj/graph/registry.hpp"
#include "vjjjj/realtime/render_loop.hpp"

#include <atomic>
#include <filesystem>
#include <mutex>
#include <memory>
#include <thread>
#include <string>
#include <vector>

namespace vjjjj::app {

class App;

// UI drawn on top of the output, on the render thread (the dev shell's ImGui GUI). The engine does
// not know which UI toolkit implements it (ARCHITECTURE.md §2).
class Overlay {
public:
    virtual ~Overlay() = default;
    virtual bool on_start(App& app, const realtime::RendererInit& init) = 0;
    virtual void draw(App& app, realtime::FrameContext& ctx) = 0;
    virtual void on_stop() = 0;
};

struct AppOptions {
    std::filesystem::path shader_dir;
    std::string open_project; // optional project to open at start
    bool start_audio = true;
    bool start_midi = true;
    std::filesystem::path shader_cache_dir; // compiled shader cache (empty = off)
    // Last session (ADR-042): restored at start when no project is given, autosaved while running
    // and on exit. Empty = off.
    std::filesystem::path session_dir;
};

// Wires the session (control thread), controllers and the render-thread engine together and
// implements the per-frame orchestration (REALTIME_ENGINE.md §2).
class App final : public realtime::IFrameRenderer {
public:
    explicit App(AppOptions options);
    ~App() override;

    // Call on the main thread before the render loop starts.
    bool init(std::string& error);
    void set_overlay(Overlay* overlay) { overlay_ = overlay; }

    // IFrameRenderer (render thread)
    bool on_start(const realtime::RendererInit& init) override;
    void record(realtime::FrameContext& ctx) override;
    void on_stop() override;

    // --- accessors for the overlay (render thread) ---
    [[nodiscard]] Session& session() { return session_; }
    [[nodiscard]] const doc::Document& doc() const { return *current_; }
    [[nodiscard]] const graph::NodeRegistry& registry() const { return registry_; }
    [[nodiscard]] engine::GraphRuntime& runtime() { return *runtime_; }
    [[nodiscard]] engine::GpuContext& gpu() { return *gpu_; }
    [[nodiscard]] engine::ShaderLibrary& shaders() { return *shaders_; }
    [[nodiscard]] engine::Recorder& recorder() { return *recorder_; }
    // Flash guard analysis of the program output (rate, limiting); read-only for the GUI.
    [[nodiscard]] const engine::FlashGuard::State& flash_state() const { return flash_guard_->state(); }
    [[nodiscard]] const control::Modulation& modulation() const { return modulation_; }
    [[nodiscard]] control::MidiState& midi() { return midi_state_; }
    [[nodiscard]] control::MidiInput& midi_input() { return midi_; }
    [[nodiscard]] control::OscState& osc() { return osc_state_; }
    [[nodiscard]] control::OscReceiver& osc_receiver() { return osc_; }
    [[nodiscard]] control::AudioInput& audio_input() { return audio_; }
    [[nodiscard]] const control::AudioFeatures& audio() const { return *audio_features_; }
    [[nodiscard]] double beats() const { return beats_; }
    [[nodiscard]] double engine_time() const { return time_; }
    [[nodiscard]] const std::vector<std::string>& startup_problems() const { return problems_; }

    // Slow device operations (socket bind, MIDI device open) run on a service thread so the
    // render thread never blocks on them.
    void request_midi_rescan() { midi_rescan_.store(true); }
    [[nodiscard]] std::vector<std::string> midi_devices() const; // service-thread snapshot

    // Timeline transport (render thread). Recording samples every mapped parameter and every
    // parameter the user touches into tracks while playing (automation recording).
    struct Transport {
        bool playing = false;
        bool recording = false;
        double position = 0.0; // beats
    } transport;
    void set_recording(bool on);
    void touch(const doc::ParamTarget& target); // GUI: the user changed this parameter
    [[nodiscard]] const std::vector<doc::ParamTarget>& recording_targets() const { return recording_targets_; }

    // Parameter definitions of a node (static ones from the registry plus, for Shader File nodes,
    // the ones of the compiled file).
    [[nodiscard]] std::vector<graph::ParamDef> params_for(const doc::Node& n) const;

    // Cues (render thread). capture_cue() stores the current document values of every node (or
    // of `only`) except file paths; launch_cue() starts a quantised fade to a stored cue.
    [[nodiscard]] doc::Cue capture_cue(std::string name, const std::vector<doc::ObjectId>* only = nullptr) const;
    void launch_cue(doc::ObjectId cue);
    [[nodiscard]] const control::CuePlayer& cue_player() const { return cue_player_; }
    void stop_cue() { cue_player_.stop(); }
    // Momentary cues (ADR-044): the look shows while held and goes back on release.
    void flash_cue(doc::ObjectId cue, bool down);
    [[nodiscard]] const control::CueFlash& cue_flash() const { return cue_flash_; }

    // Computer keyboard (ADR-044). The shell writes the keys that are down once per frame; key
    // modulators, cue / slot / lane / pattern / section keys read it on the next frame.
    control::KeyState keys;
    // Mouse over the program output (ADR-046), written by the shell once per frame for pointer
    // modulators.
    control::PointerState pointer;

    // Sections (ADR-044): song structure on the beat grid.
    void section_go(int index);
    void section_next();
    void section_prev();
    [[nodiscard]] const control::SectionPlayer& sections() const { return sections_; }

    // Tempo (render thread). The BPM itself is a document setting (doc::set_bpm).
    float tempo_nudge = 0.0f; // while held: -0.08 slows, +0.08 speeds up the beat clock (phase nudge)
    void resync_bar();        // the next bar starts now (beat 1)
    [[nodiscard]] media::ThumbnailCache& thumbnails() { return thumbnails_; }
    // Music panel playback (ADR-043). Heard by the audio analysis through the loopback capture.
    [[nodiscard]] media::MusicPlayer& music() { return music_; }

    std::vector<doc::ObjectId> preview_roots; // nodes the GUI wants evaluated for previews
    bool show_output = true;                  // draw the program output behind the GUI

private:
    // Program output to the window (letterboxed) and the projector: present_d3d12.cpp / present_metal.cpp.
    void present(realtime::FrameContext& ctx, engine::Texture& out);

    AppOptions options_;
    graph::NodeRegistry registry_;
    std::vector<std::string> problems_;
    Session session_;
    control::MidiState midi_state_;
    control::MidiInput midi_{midi_state_};
    control::OscState osc_state_;
    control::OscReceiver osc_{osc_state_};
    control::AudioInput audio_;
    control::Modulation modulation_;
    const control::AudioFeatures* audio_features_ = nullptr;
    control::AudioFeatures no_audio_;

    // render thread
    std::unique_ptr<engine::GpuContext> gpu_;
    std::unique_ptr<engine::ShaderLibrary> shaders_;
    std::unique_ptr<engine::GraphRuntime> runtime_;
    std::unique_ptr<engine::Recorder> recorder_;
    std::unique_ptr<engine::FlashGuard> flash_guard_;
    doc::DocPtr current_;
    double beats_ = 0.0;
    double time_ = 0.0;
    Overlay* overlay_ = nullptr;
    media::ThumbnailCache thumbnails_;
    media::MusicPlayer music_;
    control::CuePlayer cue_player_;
    control::CueFlash cue_flash_;
    control::SectionPlayer sections_;
    control::CueTriggers cue_triggers_;
    std::vector<doc::ObjectId> fired_cues_;
    std::vector<doc::ObjectId> released_cues_;
    control::KeyState keys_before_;
    control::KeyEdges key_edges_;
    void handle_keys(const doc::Document& d);
    control::BinTriggers bin_triggers_;
    control::PatternTriggers pattern_triggers_;
    std::vector<control::PatternTriggers::Fired> fired_patterns_;
    std::vector<control::BinTriggers::Fired> fired_slots_;
    std::vector<doc::ParamTarget> touched_;
    std::vector<doc::ParamTarget> recording_targets_;
    double last_record_time_ = 0.0;
    double last_record_pos_ = -1.0;
    std::uint64_t record_gesture_ = 0;
    void sample_automation(const doc::Document& d);

    void service_main();
    void autosave(bool force); // service thread / destructor
    doc::DocPtr autosaved_;      // the snapshot written last
    std::thread service_;
    std::atomic<bool> service_running_{false};
    std::atomic<std::uint16_t> osc_port_request_{0};
    std::atomic<bool> midi_rescan_{false};
    mutable std::mutex midi_names_mutex_; // service thread <-> UI (not render-critical)
    std::vector<std::string> midi_names_;
};

} // namespace vjjjj::app
