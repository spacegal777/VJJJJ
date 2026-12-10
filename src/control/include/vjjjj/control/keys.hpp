#pragma once

#include "vjjjj/doc/document.hpp"

#include <array>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vjjjj::control {

// Computer keys that can be bound to show controls (ADR-044). Documents store the names. Tab, Esc,
// F1-F12 and keys pressed together with Ctrl or Alt stay with the GUI and are never bindable.
inline constexpr int kKeyCount = 76;
[[nodiscard]] std::span<const std::string_view> key_names();
[[nodiscard]] int key_index(std::string_view name); // -1 if the name is not a bindable key
[[nodiscard]] std::string_view key_name(int index);  // "" when out of range

// Which bindable keys are down this frame. The shell writes it once per frame (all up while a text
// field has focus, while a key is being learned and so on); the engine only reads it.
struct KeyState {
    std::array<bool, kKeyCount> down{};
    [[nodiscard]] bool held(int i) const { return i >= 0 && i < kKeyCount && down[static_cast<std::size_t>(i)]; }
    [[nodiscard]] bool held(std::string_view name) const { return held(key_index(name)); }
};

// Presses and releases between two frames.
struct KeyEdges {
    std::array<bool, kKeyCount> pressed{};
    std::array<bool, kKeyCount> released{};
    void update(const KeyState& before, const KeyState& now);
    [[nodiscard]] bool was_pressed(int i) const { return i >= 0 && i < kKeyCount && pressed[static_cast<std::size_t>(i)]; }
    [[nodiscard]] bool was_released(int i) const { return i >= 0 && i < kKeyCount && released[static_cast<std::size_t>(i)]; }
    [[nodiscard]] bool was_pressed(std::string_view name) const { return was_pressed(key_index(name)); }
};

using KeySet = std::array<bool, kKeyCount>;

// Keys used by explicit bindings in the document: "key" modulators, cue / slot / lane / pattern /
// section keys and the section Next / Prev keys. The default cue keys are not included.
[[nodiscard]] KeySet bound_keys(const doc::Document& d);

// The key that launches cue `index`: its own key, else 1..9 for the first nine cues as long as that
// number key is not bound to anything else. -1 = none.
[[nodiscard]] int cue_key(const doc::Document& d, std::size_t index, const KeySet& bound);

enum class BindingKind { Param, Cue, Slot, Lane, Pattern, Section, SectionNext, SectionPrev };

struct KeyBinding {
    int key = -1;
    BindingKind kind = BindingKind::Param;
    doc::ObjectId id;  // modulator, cue, bin, sequencer or section
    doc::ObjectId sub; // lane id (Lane)
    int index = -1;    // slot or pattern index; cue index (Cue)
    bool by_default = false; // a cue reached through its default number key
    std::string label;
};

// Every key binding of the document, in document order (for the Keyboard panel).
void collect_key_bindings(const doc::Document& d, std::vector<KeyBinding>& out);

} // namespace vjjjj::control
