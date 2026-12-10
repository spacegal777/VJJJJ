#pragma once

#include "input_events.hpp"

#include <imgui.h>
#include "shell_services.hpp"
#include "game/barrage.hpp"
#include "game/maze.hpp"
#include "vjjjj/media/music_player.hpp"
#include "vjjjj/control/keys.hpp"
#include "i18n.hpp"
#include "theme_pack.hpp"

#include "vjjjj/app/app.hpp"
#include "vjjjj/app/media_collector.hpp"
#include "vjjjj/core/log.hpp"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace ax::NodeEditor {
struct EditorContext;
}

namespace vjjjj::shell {

struct GuiGfx; // graphics backend state: gui_gfx_d3d12.cpp / gui_gfx_metal.mm
struct GuiGfxDelete { // defined with GuiGfx, so files that only see gui.hpp need not know it
    void operator()(GuiGfx* g) const;
};

// Development GUI (Dear ImGui + imgui-node-editor) drawn over the output on the render thread.
// Every edit goes through app.session().submit(command); the GUI never mutates the Document.
class Gui final : public app::Overlay {
public:
    Gui(InputQueue& input, ShellServices& services, bool vsync, bool gui_visible = true);
    ~Gui() override;

    bool on_start(app::App& app, const realtime::RendererInit& init) override;
    void draw(app::App& app, realtime::FrameContext& ctx) override;
    void on_stop() override;

private:
    // Graphics backend (gui_gfx_d3d12.cpp / gui_gfx_metal.mm): ImGui renderer, texture ids, uploads.
    bool gfx_start(app::App& app, const realtime::RendererInit& init); // after the ImGui context and fonts exist
    void gfx_stop();
    void gfx_new_frame(realtime::FrameContext& ctx);
    void gfx_render(realtime::FrameContext& ctx);
    void rebuild_font_texture(); // calls build_fonts(); the GPU is idle
    ImTextureID texture_id(app::App& app, const engine::Texture& t); // a lasting id for a GUI-owned texture
    // Copies tightly packed RGBA8 pixels into `dst` at (x, y); dst is left ready for sampling.
    bool upload_rgba(app::App& app, realtime::FrameContext& ctx, engine::Texture& dst, std::uint32_t x, std::uint32_t y,
                     std::uint32_t w, std::uint32_t h, const std::uint8_t* rgba);

    void drain_input();
    void shortcuts(app::App& app);
    void handle_dialog_result(app::App& app);
    void menu_bar(app::App& app, realtime::FrameContext& ctx);
    void node_editor(app::App& app);
    void clean_up_graph(app::App& app, bool selection_only);
    void drop_fx_in_graph(app::App& app, doc::Fragment f, doc::ObjectId link, ImVec2 at, const std::string& label);
    void inspector(app::App& app);
    void modulators(app::App& app);
    void preview(app::App& app, realtime::FrameContext& ctx);
    void monitor(app::App& app, realtime::FrameContext& ctx);
    void settings(app::App& app);
    void timeline(app::App& app);
    void cues(app::App& app);
    void log_window();
    void program(app::App& app, realtime::FrameContext& ctx);
    // FX Browser / FX Chain (panels/fx.cpp)
    struct Chain {
        doc::ObjectId host;               // layer source, or the node before the program chain
        std::vector<doc::ObjectId> nodes; // effects in processing order
        doc::ObjectId end;                // link from the last effect (or host) to its consumer
        bool program = false;             // chain ending at the Output
    };
    struct FxPreset {
        std::string name;
        doc::Fragment chain;
    };
    void fx_browser(app::App& app);
    void fx_chain(app::App& app);
    static bool is_fx_category(const std::string& category);
    bool is_effect(app::App& app, const doc::Node& n);
    // FX chain copy / paste through the clipboard (node-fragment JSON, like Ctrl+C in the graph).
    void copy_chain(app::App& app, doc::ObjectId host, int only = -1); // only = one effect index
    bool clipboard_chain(app::App& app, doc::Fragment& out);           // a linear run of effects?
    void paste_chain(app::App& app, doc::ObjectId host, int index, bool replace);
    void chain_clipboard_menu(app::App& app, doc::ObjectId host, int after);
    std::string fx_note_;     // short confirmation in the FX Chain header ("Copied 3 effects")
    double fx_note_time_ = -10.0;
    std::string chain_input(app::App& app, const doc::Node& n);
    Chain compute_chain(app::App& app, doc::ObjectId host);
    doc::ObjectId fx_target(app::App& app);
    doc::ObjectId insert_into_chain(app::App& app, doc::ObjectId host, int index, doc::Fragment f, const std::string& label);
    doc::ObjectId add_effect(app::App& app, doc::ObjectId host, int index, const std::string& type);
    // Glitch Sequencer (panels/sequencer.cpp)
    void sequencer_panel(app::App& app);
    bool seq_param_for(app::App& app, const doc::Node& n, std::string& key, float& lo, float& hi);
    void seq_assign(app::App& app, const doc::Sequencer& s, std::size_t lane, doc::ObjectId node, const std::string& key, float lo, float hi);
    void randomize_node(app::App& app, const doc::Node& n);
    void accept_fx_drop(app::App& app, doc::ObjectId host, int index);
    void note_recent(const std::string& type);
    void load_fx_prefs();
    void save_fx_prefs();
    // Logo, loading screen and About (panels/splash.cpp)
    // A PNG built into the executable (logo, game boss), decoded on the main thread
    // (load_embedded_png in shell_platform_*.cpp) and copied to a GPU texture on the first frame.
    struct EmbeddedImage {
        std::vector<std::uint8_t> rgba;
        std::uint32_t w = 0, h = 0;
        engine::Texture tex;
        ImTextureID id{};
        bool ready = false; // uploaded and usable as an ImGui image
    };
    static void load_embedded(const char* name, EmbeddedImage& img);                      // constructor
    void create_embedded(app::App& app, EmbeddedImage& img, const wchar_t* debug_name);   // on_start
    void upload_embedded(app::App& app, realtime::FrameContext& ctx, EmbeddedImage& img); // first frame
    void splash(app::App& app);                                          // loading screen over the GUI
    void about_popup();
    bool logo_button(float size);                                        // menu bar logo; true when clicked
    EmbeddedImage logo_;
    EmbeddedImage boss_; // Beat Barrage boss: the owner's drawing as pixel art
    EmbeddedImage cover_; // Music: the playing track's cover art (re-uploaded per track)
    double splash_start_ = -1.0;  // ImGui time of the first frame
    double splash_fade_ = -1.0;   // ImGui time the fade-out started
    bool splash_done_ = false;
    bool open_about_ = false;
    // GUI language (panels/fx.cpp prefs folder, ADR-041)
    void load_language();                  // on_start: ui_prefs.txt
    void set_language(i18n::Language l);   // menu: switches now and remembers it
    std::filesystem::path ui_prefs_path_;
    // Beat Barrage mini game (panels/game.cpp, ADR-040)
    void game_panel(app::App& app, realtime::FrameContext& ctx);
    // Signal Maze mini game (panels/maze.cpp, ADR-047)
    void maze_panel(app::App& app, realtime::FrameContext& ctx);
    // Music panel (panels/music.cpp, ADR-043)
    void music_tick(app::App& app, realtime::FrameContext& ctx); // every frame: info, cover, next track
    void music_panel(app::App& app);
    void music_record(app::App& app, ImVec2 centre, float radius);
    void music_play_index(app::App& app, int index);
    void add_music(app::App& app, const std::vector<std::string>& files); // appends; plays if idle
    media::MusicPlayer::Track music_track_; // cover pixels moved to cover_
    bool music_cover_ = false;
    int music_index_ = -1;            // playlist row playing (follows music_path_ through edits)
    std::string music_path_;          // stored path of that row
    std::uint64_t music_handled_ = 0; // serial whose end / failure was acted on
    int music_fail_streak_ = 0;
    bool music_loop_ = true;
    bool music_seeking_ = false;
    float music_seek_value_ = 0.0f;
    float music_angle_ = 0.0f, music_speed_ = 0.0f, music_arm_ = 0.0f; // record motion
    // Keyboard and Sections panels, perform mode, key learning (panels/keyboard.cpp, ADR-044)
    struct KeyLearn {
        enum Target { None, Param, Cue, Slot, Lane, Pattern, Section, Next, Prev, Effect, NewEffect } target = None;
        doc::ObjectId id;  // node / cue / bin / sequencer / section
        doc::ObjectId sub; // lane
        int index = -1;    // slot / pattern
        std::string param;
        float min = 0.0f, max = 1.0f; // parameter: value when up / when held
        std::string what;             // shown while waiting
        int mode = 0;                 // key modulator mode: 0 hold, 1 toggle, 2 one-shot
        std::string fx_type;          // NewEffect: the effect added to the chain of `id`
    } key_learn_;
    void effect_key_items(const doc::ObjectId& node, const std::string& name); // FX Chain row menu
    void new_effect_key_items(doc::ObjectId host, const std::string& type, const std::string& name); // FX Browser
    bool key_learn_item(const char* label, KeyLearn l); // menu item that starts (or cancels) a learn
    void assign_key(app::App& app, int key);
    void unbind_key(app::App& app, const control::KeyBinding& b);
    void update_keys(app::App& app); // every frame after the panels: held keys -> app.keys
    void update_pointer(app::App& app); // every frame after the panels: mouse over the program -> app.pointer (ADR-046)
    void pointer_items(app::App& app, const doc::Node& n, const graph::ParamDef& p); // "Follow the pointer" menu items
    bool program_hovered_ = false;      // the Program picture was under the mouse this frame
    ImVec2 program_min_{}, program_max_{};
    void perform_badge();
    void keyboard_panel(app::App& app);
    void sections_panel(app::App& app);
    void add_section(app::App& app, const char* name, double launch, double fade, int bars);
    std::vector<control::KeyBinding> key_bindings_; // this frame
    bool perform_ = false;       // every learned key plays, whichever panel has focus
    bool graph_focused_ = false; // the graph keeps its letter keys outside perform mode
    int kb_selected_ = -1;
    game::Barrage game_;
    game::Maze maze_;
    bool maze_program_walls_ = true; // Signal Maze walls show the program output
    bool maze_map_ = true;
    bool game_focused_ = false;    // arrows / Z / X / Shift go to the game (global single-key shortcuts off)
    bool game_bg_program_ = true;  // live program output behind the playfield
    // Collect Media (panels/collect.cpp, ADR-039)
    void start_collect(app::App& app, const std::string& project_path);
    void poll_collect(app::App& app);       // every frame: relink + save when the copy is done
    void collect_menu_item(app::App& app);  // File menu
    void collect_status();                  // menu bar progress / cancel
    void collect_popup();                   // result report
    app::MediaCollector collector_;
    std::string collect_headline_, collect_report_;
    bool collect_problems_ = false;
    bool open_collect_report_ = false;
    // Theme packs (panels/theme.cpp, ADR-037)
    void theme_panel();
    void load_theme_state();                                     // start-up: active.txt and its pack
    bool load_pack(const std::string& name, std::string& error); // makes it current; requests fonts
    void save_pack(const std::string& name);                     // writes the current theme as `name`
    void switch_pack(const std::string& name);
    void build_fonts();                                          // atlas from the current theme
    void apply_font_request();                                   // frame boundary
    bool theme_dirty() const;
    void theme_message(std::string text, bool error = false);
    std::filesystem::path pack_dir(const std::string& name) const;
    std::filesystem::path theme_root_;
    std::vector<theme::PackInfo> packs_;
    std::string pack_ = "Default"; // active pack
    std::string pack_saved_;       // JSON of the active pack as loaded / saved (dirty check)
    std::string theme_msg_;
    bool theme_msg_error_ = false;
    double theme_msg_time_ = -100.0;
    std::string font_status_;      // what the last font build used
    bool font_request_ = false;  // rebuild the font atlas at the next frame boundary
    bool style_request_ = false; // copy the theme into ImGuiStyle at the next frame boundary
    bool theme_changed_ = false; // edited since loaded / saved
    bool show_theme_ = false;
    bool show_game_ = false;
    bool show_maze_ = false;
    bool show_music_ = false;
    bool show_keyboard_ = false;
    bool show_sections_ = false;
    std::string pending_pack_;     // switch waiting for the "discard changes?" answer
    bool pending_reload_ = false;  // open the "discard changes?" question this frame
    std::string pack_name_input_;
    std::string theme_filter_;
    std::vector<std::string> windows_fonts_; // file names in C:\Windows\Fonts (read when the list opens)
    // Workspaces (workspace.cpp, WORKSPACE_SYSTEM.md)
    enum class Preset { Live, Creation, FxLab, Node };
    struct PanelEntry {
        const char* name; // ImGui window name: saved layouts refer to it
        bool Gui::*flag;
    };
    struct PresetInfo {
        const char* name;
        ImGuiKey key;
        Preset preset;
    };
    static const std::vector<PanelEntry>& panels();
    static const std::vector<PresetInfo>& presets();
    static bool is_preset(const std::string& name);
    void register_workspace_handler();
    void load_workspaces();
    void store_workspace(bool to_disk);
    void switch_workspace(const std::string& name);
    void apply_pending_workspace();
    void build_preset(Preset preset);
    void dockspace();
    void dock_opened_panels();
    static bool layout_is_docked(const std::string& ini);
    void workspace_switcher();
    void workspace_menu();
    struct LayerInfo {
        const doc::Node* deck;
        const doc::Node* mixer;
        int layer; // Layer Mix input 1..6, 0 = not mixed
    };
    struct Thumb {
        int cell = -1; // atlas cell; -1 pending, -2 failed
        double duration = 0.0;
        std::string error;
    };
    void media_bin(app::App& app);
    void layers(app::App& app, realtime::FrameContext& ctx);
    // Combo for a wipe-pattern enum parameter (options from the node type's metadata, ADR-046).
    void wipe_combo(app::App& app, doc::ObjectId node, const std::string& type, const char* key, float width);
    void handle_file_drop(app::App& app);
    std::vector<LayerInfo> layer_infos(const doc::Document& d) const;
    static std::string layer_name(const LayerInfo& l);
    const Thumb& thumb_for(app::App& app, const std::string& resolved);
    void draw_thumb(const Thumb& t, ImVec2 p0, ImVec2 p1);
    doc::ObjectId bin_target(const doc::Document& d, const doc::MediaBin& b) const;
    void fire_slot(app::App& app, const doc::MediaBin& b, int index, doc::ObjectId deck);
    void add_to_bin(app::App& app, doc::ObjectId bin, int at, const std::vector<std::string>& files);
    doc::ObjectId add_layer(app::App& app, const std::vector<std::string>& clips);
    void update_thumbnails(app::App& app, realtime::FrameContext& ctx);
    void tempo_bar(app::App& app);
    void flash_indicator(app::App& app);
    void tap(app::App& app);
    void help_window();
    std::string first_free_input(app::App& app, const doc::Node& n);
    std::vector<doc::ObjectId> selected_nodes() const;
    void paste_nodes(app::App& app, ImVec2 at);
    std::pair<float, float> param_range(app::App& app, const doc::Node& n, const std::string& key);
    void check_learn(app::App& app);
    void start_record_dialog(app::App& app);

    const std::vector<std::string>& inputs_for(app::App& app, const doc::Node& n);
    std::vector<graph::ParamDef> params_for(app::App& app, const doc::Node& n);
    bool param_widget(app::App& app, const doc::Node& n, const graph::ParamDef& def);
    void param_context_menu(app::App& app, const doc::Node& n, const graph::ParamDef& def);
    // ImGui id for an engine texture shown this frame (slot: 0 preview, 1 output, 2.. layer previews).
    ImTextureID image_for(app::App& app, realtime::FrameContext& ctx, const engine::Texture* t, int slot);

    InputQueue& input_;
    ShellServices& services_;
    bool vsync_;
    bool imgui_ready_ = false;
    rhi::Device* device_ = nullptr;
    std::unique_ptr<GuiGfx, GuiGfxDelete> gfx_;
    static constexpr int kImageSlots = 10; // 0 preview, 1 output, 2.. layer previews
    ax::NodeEditor::EditorContext* editor_ = nullptr;

    bool gui_visible_ = true;
    bool show_inspector_ = true, show_modulators_ = true, show_preview_ = true, show_monitor_ = true, show_settings_ = false, show_timeline_ = true,
         show_cues_ = true, show_log_ = false;
    doc::ObjectId selected_cue_;
    bool show_help_ = false;
    bool show_bin_ = true, show_layers_ = true, show_graph_ = true, show_program_ = true, show_fx_browser_ = true, show_fx_chain_ = true;
    doc::ObjectId fx_target_;
    bool show_sequencer_ = true;
    doc::ObjectId seq_selected_;
    struct SeqLearn {
        bool active = false;
        doc::ObjectId lane;
        std::uint32_t start_count = 0;
        doc::ObjectId sequencer; // pattern learn: this sequencer's pattern ...
        int pattern = -1;        // ... with this index (lane is then invalid)
    } seq_learn_;
    std::string fx_search_, fx_category_ = "All", fx_preset_name_;
    std::set<std::string> fx_favorites_;
    std::vector<std::string> fx_recent_;
    std::vector<FxPreset> fx_presets_;
    std::filesystem::path fx_preset_dir_, fx_prefs_path_;
    float fx_random_amount_ = 0.5f;
    std::filesystem::path workspace_dir_;
    std::unordered_map<std::string, std::string> slots_; // workspace name -> ImGui settings text
    std::vector<std::string> customs_;
    std::string workspace_ = "LIVE";
    std::string pending_workspace_;
    std::string workspace_name_; // "Save workspace as" input
    bool rebuild_preset_ = false;
    double last_layout_save_ = 0.0;
    std::vector<char> was_open_; // panel visibility last frame (to dock panels opened from the menu)
    // Media bin / layers
    std::unordered_map<std::string, Thumb> thumbs_; // by resolved media path
    std::vector<media::ThumbnailCache::Result> thumb_results_;
    engine::Texture thumb_atlas_;
    ImTextureID thumb_id_{};
    int thumb_next_ = 0;
    struct BinCell {
        doc::ObjectId bin;
        int index;
        ImVec2 min, max;
    };
    struct LayerRect {
        doc::ObjectId deck;
        ImVec2 min, max;
    };
    std::vector<BinCell> bin_cells_;    // this frame's grid cells (Explorer drop targets)
    std::vector<LayerRect> layer_rects_;
    doc::ObjectId bin_page_;            // page shown in the Media Bin
    bool bin_select_page_ = false;      // force the tab bar onto bin_page_
    bool bin_focused_ = false;          // slot hotkeys active (global letter/number shortcuts off)
    doc::ObjectId add_clips_bin_;
    int add_clips_at_ = 0;
    struct SlotLearn {
        bool active = false;
        doc::ObjectId bin;
        int slot = -1;
        std::uint32_t start_count = 0;
    } slot_learn_;
    // Node editor interaction state (Blender / Node Wrangler style operations).
    std::unordered_map<std::uint64_t, ImVec2> pin_pos_; // pin anchor in canvas space, this frame
    std::vector<doc::ObjectId> pending_select_;         // select these once they appear (paste)
    doc::ObjectId drag_node_;
    ImVec2 drag_start_{};
    doc::ObjectId insert_link_;                         // link the dragged node would be spliced into
    enum class RmbGesture { None, Lazy, Knife } rmb_ = RmbGesture::None;
    doc::ObjectId rmb_from_;
    std::vector<ImVec2> knife_;
    bool search_open_ = false, search_focus_ = false;
    bool cleanup_request_ = false;
    bool fx_drop_hover_ = false; // an effect is being dragged over the graph canvas
    doc::ObjectId solo_node_;                                  // FX Chain solo (others bypassed)
    std::vector<std::pair<doc::ObjectId, bool>> solo_saved_;   // bypass states before the solo
    int frame_graph_ = 0; // frames until the graph view is fitted to its content (after Clean up)
    ImVec2 search_pos_{};
    std::string search_text_;
    std::string clipboard_cache_;
    struct CueLearn {
        bool active = false;
        doc::ObjectId cue;
        std::uint32_t start_count = 0;
    } cue_learn_;
    std::vector<core::LogLine> log_lines_;
    std::uint64_t log_seq_ = 0;
    std::uint64_t log_seen_errors_ = 0; // errors acknowledged by opening the Log window
    std::uint64_t log_errors_ = 0;
    struct KeyDrag {
        bool active = false;
        doc::ObjectId track;
        double from_t = 0.0;
        std::uint64_t gesture = 0;
    } key_drag_;
    doc::ObjectId selected_;
    std::unordered_map<doc::ObjectId, std::pair<float, float>> known_pos_; // doc positions applied to the editor
    std::uint64_t gesture_ = 0;
    std::uint64_t gesture_counter_ = 0;

    struct Learn {
        bool active = false;
        bool osc = false;
        doc::ObjectId node;
        std::string param;
        int component = 0;
        float min = 0, max = 1;
        std::uint32_t start_count = 0;
    } learn_;

    enum Purpose : int { OpenProject = 1, SaveProject, PickMedia, PickShader, RecordTo, AddClips, SaveAndCollect, AddMusic };
    doc::ObjectId dialog_node_;
    std::vector<double> tap_times_;
    std::uint64_t summary_frame_ = 0;
    realtime::IntervalSummary recent_{};
    std::vector<std::string> midi_names_;
    std::uint64_t midi_names_frame_ = 0;
    std::vector<std::string> no_inputs_;
    std::vector<std::string> output_inputs_{"src"};
};

} // namespace vjjjj::shell
