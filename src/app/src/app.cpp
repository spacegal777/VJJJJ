#include "vjjjj/app/app.hpp"

#include "vjjjj/app/session_store.hpp"
#include "vjjjj/core/log.hpp"
#include "vjjjj/doc/serialize.hpp"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>

namespace vjjjj::app {

App::App(AppOptions options) : options_(std::move(options)) {
    audio_features_ = &no_audio_;
}

App::~App() {
    if (service_running_.exchange(false) && service_.joinable()) service_.join();
    autosave(true); // what is open now comes back on the next start
    session_.stop();
    audio_.stop();
    osc_.stop();
    midi_.close_all();
}

bool App::init(std::string& error) {
    problems_ = registry_.load(options_.shader_dir);
    for (const auto& p : problems_) VJ_LOG_WARN("node registry: {}", p);
    if (!registry_.find("vjjjj.fx.blur")) {
        error = "built-in shaders not found in " + options_.shader_dir.string();
        return false;
    }
    doc::Document initial = doc::make_default_document();
    bool dirty = false;
    if (options_.open_project.empty() && !options_.session_dir.empty()) {
        if (auto last = load_last_session(options_.session_dir)) {
            initial = std::move(last->doc);
            dirty = last->dirty;
            VJ_LOG_INFO("restored the last session ({})", initial.file_path.empty() ? std::string("untitled") : initial.file_path);
        }
    }
    if (!options_.open_project.empty()) {
        auto loaded = doc::load_file(options_.open_project);
        if (loaded) {
            initial = std::move(*loaded);
        } else {
            problems_.push_back("could not open " + options_.open_project + ": " + loaded.error());
            VJ_LOG_WARN("{}", problems_.back());
        }
    }
    osc_port_request_.store(initial.settings.osc_port);
    session_.start(std::move(initial), dirty);
    if (options_.start_midi) midi_rescan_.store(true);
    if (options_.start_audio) audio_.start();
    service_running_.store(true);
    service_ = std::thread([this] { service_main(); });
    return true;
}

void App::service_main() {
    SetThreadDescription(GetCurrentThread(), L"vjjjj.service");
    std::uint16_t bound = 0;
    std::uint32_t ticks = 0;
    while (service_running_.load()) {
        const std::uint16_t want = osc_port_request_.load();
        if (want != bound) {
            osc_.start(want);
            bound = want;
        }
        if (midi_rescan_.exchange(false)) {
            midi_.open_all();
            std::scoped_lock lock(midi_names_mutex_);
            midi_names_ = midi_.device_names();
        }
        if (++ticks % 100 == 0) autosave(false); // every 10 s, only when something changed
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
}

void App::autosave(bool force) {
    if (options_.session_dir.empty()) return;
    const doc::DocPtr d = session_.latest();
    if (!d || (!force && d == autosaved_)) return;
    const auto status = session_.status();
    if (save_last_session(options_.session_dir, *d, status && status->dirty)) autosaved_ = d;
}

void App::set_recording(bool on) {
    if (on == transport.recording) return;
    transport.recording = on;
    touched_.clear();
    recording_targets_.clear();
    last_record_pos_ = -1.0;
    // One recording pass = one undo step.
    record_gesture_ = doc::ObjectId::generate().value;
}

void App::touch(const doc::ParamTarget& target) {
    if (!transport.recording) return;
    if (std::find(touched_.begin(), touched_.end(), target) == touched_.end()) touched_.push_back(target);
}

void App::sample_automation(const doc::Document& d) {
    std::vector<doc::KeyWrite> writes;
    for (const doc::ParamTarget& t : recording_targets_) {
        const engine::NodeRuntime* rt = runtime_->node(t.node);
        if (!rt) continue;
        auto it = rt->resolved.find(t.param);
        if (it == rt->resolved.end() || it->second.is_string) continue;
        doc::KeyWrite w;
        w.node = t.node;
        w.param = t.param;
        w.component = t.component;
        w.t = transport.position;
        w.v = it->second.v[static_cast<std::size_t>(std::clamp(t.component, 0, 3))];
        w.overwrite_from = last_record_pos_;
        writes.push_back(std::move(w));
    }
    last_record_pos_ = transport.position;
    if (!writes.empty()) session_.submit(doc::write_keys(std::move(writes), record_gesture_));
    (void)d;
}

std::vector<graph::ParamDef> App::params_for(const doc::Node& n) const {
    const graph::NodeTypeDesc* desc = registry_.find(n.type);
    if (!desc) return {};
    std::vector<graph::ParamDef> out = desc->meta.params;
    if (desc->kind == graph::NodeKind::ShaderFile && runtime_ && current_) {
        if (const engine::ShaderLibrary::Entry* e = runtime_->shader_entry(*current_, n); e && e->generation > 0) {
            out.insert(out.end(), e->meta.params.begin(), e->meta.params.end());
        }
    }
    return out;
}

doc::Cue App::capture_cue(std::string name, const std::vector<doc::ObjectId>* only) const {
    doc::Cue cue;
    cue.id = doc::ObjectId::generate();
    cue.name = std::move(name);
    if (!current_) return cue;
    for (const doc::Node& n : current_->nodes) {
        if (only && std::find(only->begin(), only->end(), n.id) == only->end()) continue;
        for (const graph::ParamDef& p : params_for(n)) {
            // File paths are not part of a cue: recalling one must never start loading media.
            if (p.type == graph::ParamType::String && !p.file_filter.empty() && p.file_filter != "multiline") continue;
            auto it = n.params.find(p.key);
            doc::CueValue v;
            v.node = n.id;
            v.param = p.key;
            v.value = it != n.params.end() ? it->second : p.default_value();
            v.snap = p.type == graph::ParamType::Enum || p.type == graph::ParamType::Bool || p.type == graph::ParamType::String;
            cue.values.push_back(std::move(v));
        }
    }
    return cue;
}

void App::resync_bar() {
    beats_ = std::ceil(beats_ / 4.0 - 1e-9) * 4.0;
}

void App::launch_cue(doc::ObjectId id) {
    if (!current_) return;
    if (const doc::Cue* c = current_->find_cue(id)) cue_player_.launch(*c, beats_);
}

void App::flash_cue(doc::ObjectId id, bool down) {
    if (!current_) return;
    if (!down) {
        cue_flash_.release(id);
        return;
    }
    if (const doc::Cue* c = current_->find_cue(id)) cue_flash_.press(*c, beats_);
}

void App::section_go(int index) {
    if (current_) (void)sections_.go(*current_, index, beats_, cue_player_);
}

void App::section_next() {
    if (current_) (void)sections_.next(*current_, beats_, cue_player_);
}

void App::section_prev() {
    if (current_) (void)sections_.prev(*current_, beats_, cue_player_);
}

// Key presses of this frame (written by the shell on the previous one) fire cues, media bin slots,
// sequencer patterns and sections. Key modulators and lane keys read the held state directly.
void App::handle_keys(const doc::Document& d) {
    key_edges_.update(keys_before_, keys);
    keys_before_ = keys;
    if (std::none_of(key_edges_.pressed.begin(), key_edges_.pressed.end(), [](bool b) { return b; }) &&
        std::none_of(key_edges_.released.begin(), key_edges_.released.end(), [](bool b) { return b; }))
        return;
    const control::KeySet bound = control::bound_keys(d);
    for (std::size_t i = 0; i < d.cues.size(); ++i) {
        const doc::Cue& c = d.cues[i];
        const int k = control::cue_key(d, i, bound);
        if (k < 0) continue;
        if (key_edges_.was_pressed(k)) {
            if (c.momentary) cue_flash_.press(c, beats_);
            else cue_player_.launch(c, beats_);
        }
        if (c.momentary && key_edges_.was_released(k)) cue_flash_.release(c.id);
    }
    for (const doc::MediaBin& b : d.bins) {
        if (!d.find_node(b.target)) continue;
        for (const doc::BinSlot& sl : b.slots)
            if (!sl.path.empty() && key_edges_.was_pressed(control::key_index(sl.key))) session_.submit(doc::load_clip(b.target, sl.path));
    }
    for (const doc::Sequencer& q : d.sequencers) {
        for (std::size_t i = 0; i < q.patterns.size(); ++i) {
            if (!key_edges_.was_pressed(control::key_index(q.patterns[i].key)) || q.active == static_cast<int>(i)) continue;
            doc::Sequencer e = q;
            e.active = static_cast<int>(i);
            session_.submit(doc::update_sequencer(std::move(e)));
            break;
        }
    }
    if (d.sections.list.empty()) return;
    if (key_edges_.was_pressed(d.sections.next_key)) (void)sections_.next(d, beats_, cue_player_);
    if (key_edges_.was_pressed(d.sections.prev_key)) (void)sections_.prev(d, beats_, cue_player_);
    for (std::size_t i = 0; i < d.sections.list.size(); ++i)
        if (key_edges_.was_pressed(control::key_index(d.sections.list[i].key))) (void)sections_.go(d, static_cast<int>(i), beats_, cue_player_);
}

std::vector<std::string> App::midi_devices() const {
    std::scoped_lock lock(midi_names_mutex_);
    return midi_names_;
}

bool App::on_start(const realtime::RendererInit& init) {
    std::string err;
    gpu_ = std::make_unique<engine::GpuContext>();
    if (!gpu_->init(*init.device, init.frames_in_flight, err)) {
        VJ_LOG_ERROR("GPU context: {}", err);
        return false;
    }
    shaders_ = std::make_unique<engine::ShaderLibrary>();
    shaders_->set_cache_dir(options_.shader_cache_dir);
    if (!shaders_->init(*init.device, gpu_->root_signature(), gpu_->root_signature_ex(), err)) {
        VJ_LOG_ERROR("shader library: {}", err);
        return false;
    }
    runtime_ = std::make_unique<engine::GraphRuntime>(*gpu_, *shaders_, registry_);
    recorder_ = std::make_unique<engine::Recorder>(*gpu_, *shaders_, options_.shader_dir / "builtin" / "present.hlsl");
    current_ = session_.latest();
    // Warm the shader cache for every built-in node so adding nodes during a show is instant.
    for (const graph::NodeTypeDesc& t : registry_.types()) {
        if (!t.shader_path.empty()) (void)shaders_->get(t.shader_path);
    }
    (void)shaders_->get(options_.shader_dir / "builtin" / "video_fit.hlsl");
    (void)shaders_->get(options_.shader_dir / "builtin" / "deck_mix.hlsl");
    (void)shaders_->get(options_.shader_dir / "builtin" / "wet_mix.hlsl");
    (void)shaders_->get(options_.shader_dir / "builtin" / "present.hlsl");
    flash_guard_ = std::make_unique<engine::FlashGuard>(*gpu_, *shaders_, options_.shader_dir / "builtin" / "flash_probe.hlsl",
                                                        options_.shader_dir / "builtin" / "flash_limit.hlsl");
    (void)shaders_->get(options_.shader_dir / "builtin" / "flash_probe.hlsl");
    (void)shaders_->get(options_.shader_dir / "builtin" / "flash_limit.hlsl");
    (void)shaders_->get(options_.shader_dir / "builtin" / "text_compose.hlsl");
    if (overlay_ && !overlay_->on_start(*this, init)) return false;
    return true;
}

void App::on_stop() {
    if (overlay_) overlay_->on_stop();
    recorder_.reset();
    flash_guard_.reset();
    runtime_.reset();
    shaders_.reset();
    gpu_.reset();
    if (current_) session_.retire(std::move(current_));
}

void App::record(realtime::FrameContext& ctx) {
    gpu_->begin_frame(ctx.cmd, ctx.frame_slot);
    shaders_->poll();

    // Adopt the newest document snapshot (ARCHITECTURE.md §4: frame-boundary swap).
    if (doc::DocPtr latest = session_.latest(); latest != current_) {
        session_.retire(std::move(current_));
        current_ = std::move(latest);
    }
    const doc::Document& d = *current_;
    osc_port_request_.store(d.settings.osc_port, std::memory_order_relaxed);

    time_ = ctx.engine_time;
    beats_ += ctx.delta_time * d.settings.bpm / 60.0 * (1.0 + static_cast<double>(tempo_nudge));
    audio_features_ = audio_.running() ? &audio_.read() : &no_audio_;
    modulation_.evaluate(d, {time_, beats_}, {&midi_state_, &osc_state_, audio_features_, &keys, &pointer});

    // Cues: MIDI/OSC triggers, then the running launch. When a fade completes its values are
    // committed to the document; the player holds them until that snapshot arrives.
    fired_cues_.clear();
    released_cues_.clear();
    cue_triggers_.poll(d, &midi_state_, &osc_state_, fired_cues_, &released_cues_);
    for (doc::ObjectId id : fired_cues_) {
        if (const doc::Cue* c = d.find_cue(id)) {
            if (c->momentary) cue_flash_.press(*c, beats_);
            else cue_player_.launch(*c, beats_);
        }
    }
    for (doc::ObjectId id : released_cues_) cue_flash_.release(id);
    handle_keys(d);
    if (cue_player_.update(d, beats_, time_)) session_.submit(doc::recall_cue(cue_player_.cue()));
    sections_.update(d, beats_, cue_player_);
    cue_flash_.update(beats_);
    // Media bin slots fired by MIDI/OSC load into the bin's target layer.
    fired_slots_.clear();
    bin_triggers_.poll(d, &midi_state_, &osc_state_, fired_slots_);
    for (const auto& f : fired_slots_) {
        const doc::MediaBin* b = d.find_bin(f.bin);
        if (!b || f.slot < 0 || f.slot >= static_cast<int>(b->slots.size()) || !d.find_node(b->target)) continue;
        const std::string& path = b->slots[static_cast<std::size_t>(f.slot)].path;
        if (!path.empty()) session_.submit(doc::load_clip(b->target, path));
    }

    // Glitch sequencer patterns switched by MIDI notes.
    fired_patterns_.clear();
    pattern_triggers_.poll(d, &midi_state_, fired_patterns_);
    for (const auto& f : fired_patterns_) {
        const doc::Sequencer* q = d.find_sequencer(f.sequencer);
        if (!q || q->active == f.pattern) continue;
        doc::Sequencer e = *q;
        e.active = f.pattern;
        session_.submit(doc::update_sequencer(std::move(e)));
    }

    // Timeline transport.
    if (transport.playing) {
        transport.position += ctx.delta_time * d.settings.bpm / 60.0;
        if (transport.position >= d.timeline.length) {
            if (d.timeline.loop) {
                transport.position = std::fmod(transport.position, d.timeline.length);
                last_record_pos_ = -1.0; // wrapped: do not overwrite across the loop point
            } else {
                transport.position = d.timeline.length;
                transport.playing = false;
            }
        }
    }
    if (transport.recording) {
        recording_targets_ = touched_;
        for (const doc::Mapping& m : d.mappings) {
            const doc::ParamTarget t{m.node, m.param, m.component};
            if (std::find(recording_targets_.begin(), recording_targets_.end(), t) == recording_targets_.end()) recording_targets_.push_back(t);
        }
    }
    control::TimelinePlayback playback{transport.playing ? &d.timeline : nullptr, transport.position,
                                       transport.recording ? &recording_targets_ : nullptr};

    runtime_->update(d, preview_roots);
    engine::FrameInputs in;
    in.time = time_;
    in.delta = ctx.delta_time;
    in.beats = beats_;
    in.bpm = d.settings.bpm;
    in.frame = ctx.frame_number;
    in.audio = audio_features_;
    in.modulation = &modulation_;
    in.timeline = transport.playing ? &playback : nullptr;
    in.cues = &cue_player_;
    in.flash = &cue_flash_;
    runtime_->execute(ctx.cmd, d, in);
    if (transport.recording && transport.playing && time_ - last_record_time_ >= 1.0 / 20.0) {
        last_record_time_ = time_;
        sample_automation(d);
    }

    // Flash guard: measure the program output; in Limit mode the display, projector and recorder
    // get the limited copy (previews in the GUI keep showing the unlimited output).
    const auto guard_mode = static_cast<engine::FlashGuard::Mode>(std::clamp(d.settings.flash_guard, 0, 2));
    flash_guard_->measure(ctx.cmd, runtime_->output(), guard_mode, time_, ctx.frame_number);
    engine::Texture& out = flash_guard_->limit(ctx.cmd, runtime_->output(), guard_mode, d.settings.flash_limit, ctx.delta_time);
    recorder_->capture(ctx.cmd, out, time_);

    // Program output to the window (letterboxed).
    const float black[4] = {0, 0, 0, 1};
    ctx.cmd->ClearRenderTargetView(ctx.rtv, black, 0, nullptr);
    const engine::ShaderLibrary::Entry& present = shaders_->get(options_.shader_dir / "builtin" / "present.hlsl");
    if (show_output && present.pso) {
        engine::PassConstants c{};
        c.res[0] = static_cast<float>(ctx.width);
        c.res[1] = static_cast<float>(ctx.height);
        c.res[2] = 1.0f / static_cast<float>(ctx.width);
        c.res[3] = 1.0f / static_cast<float>(ctx.height);
        c.params[0] = 1.0f; // letterbox
        gpu_->transition(ctx.cmd, out, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        std::array<const engine::Texture*, engine::kTableSize> table{&out};
        gpu_->draw_fullscreen(ctx.cmd, present.pso.Get(), ctx.rtv, ctx.width, ctx.height, gpu_->upload_constants(c), gpu_->bind_table(table));
    }
    // Projector output: program only, never the GUI.
    if (ctx.output_buffer) {
        ctx.cmd->ClearRenderTargetView(ctx.output_rtv, black, 0, nullptr);
        if (present.pso) {
            engine::PassConstants c{};
            c.res[0] = static_cast<float>(ctx.output_width);
            c.res[1] = static_cast<float>(ctx.output_height);
            c.res[2] = 1.0f / static_cast<float>(ctx.output_width);
            c.res[3] = 1.0f / static_cast<float>(ctx.output_height);
            c.params[0] = 1.0f;
            gpu_->transition(ctx.cmd, out, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            std::array<const engine::Texture*, engine::kTableSize> table{&out};
            gpu_->draw_fullscreen(ctx.cmd, present.pso.Get(), ctx.output_rtv, ctx.output_width, ctx.output_height,
                                  gpu_->upload_constants(c), gpu_->bind_table(table));
        }
    }
    if (overlay_) overlay_->draw(*this, ctx);
}

} // namespace vjjjj::app
