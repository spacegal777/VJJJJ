#pragma once

#include "vjjjj/doc/document.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace vjjjj::doc {

// An edit is a function applied to a copy of the current document (copy-on-write, see
// ARCHITECTURE.md §4). It returns false to reject the edit (nothing changes, nothing is recorded).
using EditFn = std::function<bool(Document&)>;

struct Command {
    enum class Kind { Edit, Undo, Redo, Replace, Save, Load };
    Kind kind = Kind::Edit;
    std::string label;
    EditFn edit;
    // Consecutive edits with the same non-zero merge key form one undo step (e.g. a slider drag).
    std::uint64_t merge_key = 0;
    bool undoable = true;
    // Undoing this step also moves nodes back (normally undo keeps the current node positions).
    bool layout_step = false;
    std::shared_ptr<Document> replacement; // Kind::Replace (new / load)
    std::string path;                      // Kind::Save (empty = current file_path), Kind::Load
};

using CommandPtr = std::unique_ptr<Command>;

// --- command factories --------------------------------------------------------------
CommandPtr add_node(ObjectId id, std::string type, float x, float y, ParamMap defaults = {});
CommandPtr remove_node(ObjectId id);
CommandPtr connect(ObjectId from, ObjectId to, std::string input);
CommandPtr disconnect(ObjectId to, std::string input);
CommandPtr remove_link(ObjectId link);
CommandPtr set_param(ObjectId node, std::string key, Value value, std::uint64_t gesture = 0);
CommandPtr set_node_pos(ObjectId node, float x, float y);
struct NodePos {
    ObjectId node;
    float x = 0, y = 0;
};
// Moves many nodes as one undo step (Clean up graph). Unknown ids are skipped.
CommandPtr set_node_positions(std::vector<NodePos> positions, std::string label = "Clean up graph");
CommandPtr set_bypass(ObjectId node, bool bypass);
CommandPtr set_label(ObjectId node, std::string label);

CommandPtr add_modulator(ObjectId id, std::string type, ParamMap params = {});
CommandPtr remove_modulator(ObjectId id);
CommandPtr set_modulator_param(ObjectId mod, std::string key, Value value, std::uint64_t gesture = 0);

CommandPtr add_mapping(Mapping m);
CommandPtr update_mapping(Mapping m, std::uint64_t gesture = 0);
CommandPtr remove_mapping(ObjectId id);

// --- timeline ---
struct KeyWrite {
    ObjectId node;
    std::string param;
    int component = 0;
    double t = 0.0;
    float v = 0.0f;
    double overwrite_from = -1.0; // >= 0: remove existing keys in (overwrite_from, t) first
};
CommandPtr add_track(Track track);
CommandPtr remove_track(ObjectId track);
CommandPtr set_track_enabled(ObjectId track, bool enabled);
CommandPtr set_key(ObjectId track, Key key, std::uint64_t gesture = 0); // replaces a key at the same time
CommandPtr move_key(ObjectId track, double from_t, Key key, std::uint64_t gesture = 0);
CommandPtr remove_key(ObjectId track, double t);
CommandPtr write_keys(std::vector<KeyWrite> writes, std::uint64_t gesture); // automation recording
CommandPtr set_timeline(double length, bool loop);

// --- cues ---
CommandPtr add_cue(Cue cue);                    // appended (or inserted at `index` if >= 0)
CommandPtr remove_cue(ObjectId cue);
CommandPtr update_cue(Cue cue, std::uint64_t gesture = 0); // replaces the cue with the same id
CommandPtr move_cue(ObjectId cue, int new_index);
// Writes the cue's stored values into the nodes (the end of a cue launch). Missing nodes are skipped.
CommandPtr recall_cue(ObjectId cue);

// --- node editing helpers (copy/paste, Node Wrangler-style operations) ---
// Copies `ids` and the links among them. Media paths become absolute so a paste into another
// project still finds the files.
[[nodiscard]] Fragment extract_fragment(const Document& d, const std::vector<ObjectId>& ids);
// Fresh ids for every node and link, positions moved so the fragment's top-left is at (x, y).
[[nodiscard]] Fragment with_new_ids(Fragment f, float x, float y);
// Fresh modulator ids, so the inserted copy gets its own macros / LFOs (presets) instead of
// sharing the document's (copy and paste keeps the ids and so shares them).
[[nodiscard]] Fragment with_new_modulator_ids(Fragment f);
CommandPtr insert_fragment(Fragment f, std::string label = "Paste");
// Splices `node` into `link`: from -> node.input, node -> link's destination. One undo step.
CommandPtr insert_on_link(ObjectId link, ObjectId node, std::string input);
// Removes a node and reconnects whatever fed its first connected input to everything it fed.
CommandPtr dissolve_node(ObjectId node);
CommandPtr remove_links(std::vector<ObjectId> links);
CommandPtr set_bypass_many(std::vector<ObjectId> nodes, bool bypass);

// --- FX chains (FX_PROCESSING_PIPELINE.md §4) ---
// Inserts a linear run of nodes (a chain preset or a single effect) into an FX chain: spliced into
// `link` (head's `head_input` takes the link's source, the tail feeds the link's destination), or
// appended after `host` when there is no link. One undo step.
CommandPtr insert_chain(Fragment chain, std::string head_input, ObjectId link, ObjectId host, std::string label = "Add effect");
// Replaces a linear run of chain nodes (`old`, in processing order; `old_head_input` is the input
// of old.front() fed from before the chain) with `chain`: whatever fed the old head feeds the new
// head's `head_input`, and the new tail feeds everything the old tail fed. The old nodes go with
// their links, mappings, tracks and cue values. One undo step.
CommandPtr replace_chain(std::vector<ObjectId> old, std::string old_head_input, Fragment chain, std::string head_input,
                         std::string label = "Paste effects");
// Swaps two adjacent chain nodes: `a` (whose chain input is `a_input`) directly feeds `b`.
CommandPtr swap_adjacent(ObjectId a, std::string a_input, ObjectId b);

// --- clip decks ---
// Replaces the deck's clip list (renumbers clip.N). `active` is kept on the same clip when possible.
CommandPtr set_deck_clips(ObjectId deck, std::vector<std::string> clips);
// Triggers a clip. Consecutive triggers on one deck merge into one undo step.
CommandPtr trigger_clip(ObjectId deck, int index);
// Plays `path` on a deck: triggers the clip if the deck already lists it (compared after resolving
// against the project), otherwise appends it to the deck's clip list first. Merges like trigger_clip.
CommandPtr load_clip(ObjectId deck, std::string path);

// --- glitch sequencers ---
CommandPtr add_sequencer(Sequencer s);
CommandPtr update_sequencer(Sequencer s, std::uint64_t gesture = 0); // replaces the one with the same id
// Removes the sequencer, its "seq" modulators and their mappings (one undo step).
CommandPtr remove_sequencer(ObjectId id);

// --- media bins ---
CommandPtr add_bin(MediaBin bin);
CommandPtr remove_bin(ObjectId bin);
CommandPtr update_bin(MediaBin bin, std::uint64_t gesture = 0); // replaces the bin with the same id
CommandPtr move_bin(ObjectId bin, int new_index);

// --- music playlist ---
CommandPtr set_music(Music m, std::uint64_t gesture = 0); // gesture merges a volume drag into one step

// --- sections (ADR-044) ---
// Replaces the section list and settings; `new_cues` are appended to the cues in the same undo
// step (a section added together with the look it recalls).
CommandPtr set_sections(Sections s, std::vector<Cue> new_cues = {}, std::uint64_t gesture = 0);

CommandPtr set_settings(Settings s);
CommandPtr set_bpm(float bpm);

CommandPtr undo();
CommandPtr redo();
CommandPtr replace_document(std::shared_ptr<Document> doc, std::string label);
CommandPtr save(std::string path = {});
CommandPtr load(std::string path);

// A starting document: gradient + noise blended, through feedback, into the output.
Document make_default_document();

} // namespace vjjjj::doc
