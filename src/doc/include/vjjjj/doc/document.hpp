#pragma once

#include "vjjjj/core/object_id.hpp"

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vjjjj::doc {

using core::ObjectId;

// A parameter value. Numbers are always stored as 4 floats (scalars use x); strings
// (file paths, OSC addresses) use `s`. The meaning comes from the ParamDef of the node type.
struct Value {
    std::array<float, 4> v{};
    std::string s;
    bool is_string = false;

    static Value number(float x, float y = 0, float z = 0, float w = 0) { return {{x, y, z, w}, {}, false}; }
    static Value string(std::string str) { return {{}, std::move(str), true}; }
    friend bool operator==(const Value&, const Value&) = default;
};

using ParamMap = std::map<std::string, Value>;

struct Node {
    ObjectId id;
    std::string type;       // e.g. "vjjjj.fx.blur"
    int type_version = 1;
    std::string label;
    float x = 0, y = 0;     // editor position (part of the document so layouts are saved)
    bool bypass = false;
    ParamMap params;        // values that differ from defaults (missing -> default)
    std::string extra_json; // unknown fields preserved verbatim on load/save
};

struct Link {
    ObjectId id;
    ObjectId from;          // source node (every node has exactly one texture output)
    ObjectId to;            // destination node
    std::string to_input;   // destination input name
};

struct Modulator {
    ObjectId id;
    std::string type;       // "lfo" | "random" | "midi_cc" | "osc" | "audio"
    std::string label;
    ParamMap params;
};

enum class MapMode : int { Replace = 0, Add = 1, Multiply = 2 };

struct Mapping {
    ObjectId id;
    ObjectId source;        // modulator
    ObjectId node;          // target node
    std::string param;      // target parameter key
    int component = 0;      // 0..3 for vector/colour params
    float min = 0.0f;
    float max = 1.0f;
    MapMode mode = MapMode::Replace;
    // MOD-2 shaping, applied to the modulator value (0..1) in this order: smoothing, curve, steps.
    int curve = 0;          // 0 linear, 1 exponential, 2 logarithmic, 3 S-curve
    float smooth = 0.0f;    // one-pole time constant in seconds of engine time (0 = off)
    int steps = 0;          // quantise to this many levels (0 or 1 = off)
};

// Timeline (ROADMAP M9): keyframe tracks on parameters, in beats. A timeline is a modulation
// source: while it plays, enabled tracks replace the parameter's base value (MODULATION_SYSTEM §2).
enum class Interp : int { Smooth = 0, Linear = 1, Step = 2 };

struct Key {
    double t = 0.0; // beats
    float v = 0.0f;
    Interp interp = Interp::Smooth; // interpolation towards the next key
    friend bool operator==(const Key&, const Key&) = default;
};

struct Track {
    ObjectId id;
    ObjectId node;
    std::string param;
    int component = 0;
    bool enabled = true;
    std::vector<Key> keys; // sorted by t
};

struct ParamTarget {
    ObjectId node;
    std::string param;
    int component = 0;
    friend bool operator==(const ParamTarget&, const ParamTarget&) = default;
};

struct Timeline {
    double length = 16.0; // beats
    bool loop = true;
    std::vector<Track> tracks;
    [[nodiscard]] const Track* find(ObjectId node, const std::string& param, int component) const;
};

// Cues (ROADMAP M11): stored parameter states ("scenes") recalled live. Launching a cue starts at
// the next quantise boundary and fades every stored parameter to its value over `fade` beats;
// when the fade ends the values are written into the document (one undo step).
struct CueValue {
    ObjectId node;
    std::string param;
    Value value;
    bool snap = false; // switch at the middle of the fade instead of interpolating (enum/bool)
    friend bool operator==(const CueValue&, const CueValue&) = default;
};

struct Cue {
    ObjectId id;
    std::string name;
    std::vector<CueValue> values;
    double fade = 2.0;      // beats; 0 = cut
    double quantize = 1.0;  // beats; launch waits for the next multiple (0 = immediately)
    int midi_note = -1;     // trigger: MIDI note number (-1 = none)
    int midi_channel = 0;   // 1..16, 0 = any
    std::string osc_address; // trigger: OSC address (value > 0.5 launches)
    std::string key;         // trigger: computer key name (control::key_names(), "" = none), ADR-044
    bool momentary = false;  // while the trigger is held the look shows, on release it goes back
    std::string extra_json;  // unknown fields preserved
};

// Media bins (VDMX-style media browser): pages of clip slots that are independent of the layers.
// Triggering a slot loads its file into the bin's target layer (a clip deck), see doc::load_clip.
struct BinSlot {
    std::string path;         // media file; empty = empty cell
    int midi_note = -1;       // trigger: MIDI note number (-1 = none)
    int midi_channel = 0;     // 1..16, 0 = any
    std::string osc_address;  // trigger: OSC address (value > 0.5 fires)
    std::string key;          // trigger: computer key name ("" = none)
    std::string extra_json;   // unknown fields preserved
    friend bool operator==(const BinSlot&, const BinSlot&) = default;
};

struct MediaBin {
    ObjectId id;
    std::string name;
    ObjectId target;          // clip deck that receives triggered slots (may be missing)
    int columns = 8;          // grid width in the GUI
    std::vector<BinSlot> slots;
    std::string extra_json;   // unknown fields preserved
    friend bool operator==(const MediaBin&, const MediaBin&) = default;
};

// Glitch sequencer (GLITCH_SEQUENCER.md, ADR-032): step lanes that drive parameters through
// ordinary mappings from modulators of type "seq" (params: sequencer, lane = hex ids, slot).
struct SeqCell {
    bool on = false;
    float probability = 1.0f; // 0..1
    float velocity = 1.0f;    // 0..1, scales the lane value
    int ratchet = 1;          // 1..4 hits inside the step
    friend bool operator==(const SeqCell&, const SeqCell&) = default;
};

struct SeqLane {
    ObjectId id;
    std::string name;
    int kind = 0;             // 0 gate (envelope), 1 pool (one target per hit, chosen at random), 2 trigger (short pulse)
    float attack = 0.0f;      // envelope in steps
    float hold = 0.5f;
    float release = 0.5f;
    int pool = 1;             // number of targets (slots) of a pool lane
    int input = 0;            // live hits: 0 none, 1 MIDI note, 2 audio onset, 3 computer key
    int midi_note = -1;
    int midi_channel = 0;
    std::string key;          // input 3: computer key name
    std::string extra_json;
    friend bool operator==(const SeqLane&, const SeqLane&) = default;
};

struct SeqPattern {
    std::string name;
    std::vector<std::vector<SeqCell>> cells; // [lane][step]; missing cells are off
    int midi_note = -1;   // a note-on of this note makes the pattern active (-1 = none)
    int midi_channel = 0; // 1..16, 0 = any
    std::string key;      // a press of this computer key makes the pattern active ("" = none)
    friend bool operator==(const SeqPattern&, const SeqPattern&) = default;
};

struct Sequencer {
    ObjectId id;
    std::string name;
    int steps = 16;              // 1..64
    float division = 4.0f;       // steps per beat (4 = 1/16 notes, 3 = 1/8 triplets)
    float swing = 0.0f;          // 0..0.75, delays odd steps
    std::uint32_t seed = 1;
    bool playing = true;
    int active = 0;              // pattern index
    std::vector<SeqLane> lanes;
    std::vector<SeqPattern> patterns;
    std::string extra_json;
    friend bool operator==(const Sequencer&, const Sequencer&) = default;
};

// Music panel playlist (ADR-043). Which track plays and where is runtime state, not saved.
struct Music {
    std::vector<std::string> tracks; // audio file paths (relative to the project where possible)
    float volume = 0.8f;             // 0..1
    std::string extra_json;          // unknown fields preserved
    friend bool operator==(const Music&, const Music&) = default;
};

// Sections (ADR-044): the song structure of a show (intro, build-up, drop ...). Each section
// recalls a cue; Next / Prev keys and per-section keys move through them, launched on the beat grid,
// and a section may move on by itself after a number of bars. Which section plays is runtime state.
struct Section {
    ObjectId id;
    std::string name;
    ObjectId cue;           // the look this section recalls
    int bars = 0;           // move on to the next section after this many bars (0 = stay)
    double launch = 4.0;    // beats: starts at the next multiple (0 = at once, 4 = next bar)
    double fade = -1.0;     // beats; < 0 = the cue's own fade
    std::string key;        // computer key that jumps to this section ("" = none)
    std::string extra_json; // unknown fields preserved
    friend bool operator==(const Section&, const Section&) = default;
};

struct Sections {
    std::vector<Section> list;
    std::string next_key = "Space";
    std::string prev_key = "Backspace";
    bool auto_advance = true; // follow each section's `bars`
    bool loop = false;        // after the last section start again at the first
    std::string extra_json;   // unknown fields preserved
    friend bool operator==(const Sections&, const Sections&) = default;
};

struct Settings {
    std::uint32_t width = 1920;
    std::uint32_t height = 1080;
    double fps = 60.0;          // recording rate
    float bpm = 120.0f;
    std::uint16_t osc_port = 9000;
    // Flash guard on the program output (FX_LIBRARY.md §6, ADR-033): 0 off, 1 warn, 2 limit.
    int flash_guard = 1;
    float flash_limit = 3.0f; // flashes per second
};

// A set of nodes and the links between them, cut out of a document (copy/paste, duplicate).
struct Fragment {
    std::vector<Node> nodes;
    std::vector<Link> links; // only links whose both ends are in `nodes`
    // Mappings onto these nodes and the modulators they read (macros, LFOs ...). On insert, a
    // modulator whose id already exists in the document is shared, otherwise it is added.
    std::vector<Modulator> modulators;
    std::vector<Mapping> mappings;
};

// Clip decks keep their clip list as string parameters "clip.0", "clip.1", ... (media paths).
[[nodiscard]] inline bool is_clip_key(const std::string& key) { return key.rfind("clip.", 0) == 0; }
// Parameters holding media file paths (made relative to the project on save).
[[nodiscard]] inline bool is_media_path_key(const std::string& key) { return key == "path" || is_clip_key(key); }
[[nodiscard]] std::vector<std::string> deck_clips(const Node& n); // clip.0 .. clip.N-1 in order

inline constexpr int kSchemaVersion = 1;

struct Document {
    Settings settings;
    std::vector<Node> nodes;
    std::vector<Link> links;
    std::vector<Modulator> modulators;
    std::vector<Mapping> mappings;
    Timeline timeline;
    std::vector<Cue> cues;
    std::vector<MediaBin> bins;
    std::vector<Sequencer> sequencers;
    Music music;
    Sections sections;
    std::string extra_json;     // unknown top-level fields preserved

    // Not serialized. Bumped by commands so the renderer knows what changed.
    std::uint64_t structure_version = 0; // nodes/links/types/bypass/canvas size
    std::uint64_t value_version = 0;     // parameters, modulators, mappings, positions
    std::string file_path;               // where it was loaded from / saved to (UTF-8)

    [[nodiscard]] const Node* find_node(ObjectId id) const;
    [[nodiscard]] Node* find_node(ObjectId id);
    [[nodiscard]] const Modulator* find_modulator(ObjectId id) const;
    [[nodiscard]] Modulator* find_modulator(ObjectId id);
    [[nodiscard]] const Cue* find_cue(ObjectId id) const;
    [[nodiscard]] const MediaBin* find_bin(ObjectId id) const;
    [[nodiscard]] const Sequencer* find_sequencer(ObjectId id) const;
    [[nodiscard]] const Link* find_input_link(ObjectId to, const std::string& input) const;
    // True if `to` is reachable from `from` following links downstream (from -> ... -> to).
    [[nodiscard]] bool reaches(ObjectId from, ObjectId to) const;
};

} // namespace vjjjj::doc
