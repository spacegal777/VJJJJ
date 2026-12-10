#include "vjjjj/control/keys.hpp"

#include <algorithm>
#include <format>

namespace vjjjj::control {
namespace {

constexpr std::array<std::string_view, kKeyCount> kNames = {
    "A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M", "N", "O", "P", "Q", "R", "S", "T", "U", "V", "W", "X", "Y", "Z",
    "0", "1", "2", "3", "4", "5", "6", "7", "8", "9",
    "Space", "Enter", "Backspace", "Delete", "Insert", "Home", "End", "PageUp", "PageDown", "Left", "Right", "Up", "Down",
    "-", "=", "[", "]", "\\", ";", "'", ",", ".", "/", "`",
    "Num0", "Num1", "Num2", "Num3", "Num4", "Num5", "Num6", "Num7", "Num8", "Num9",
    "Num.", "Num/", "Num*", "Num-", "Num+", "NumEnter",
};

void mark(KeySet& s, std::string_view name) {
    if (const int i = key_index(name); i >= 0) s[static_cast<std::size_t>(i)] = true;
}

std::string node_name(const doc::Document& d, doc::ObjectId id) {
    const doc::Node* n = d.find_node(id);
    if (!n) return "?";
    if (!n->label.empty()) return n->label;
    const auto dot = n->type.rfind('.');
    return dot == std::string::npos ? n->type : n->type.substr(dot + 1);
}

} // namespace

std::span<const std::string_view> key_names() { return kNames; }

int key_index(std::string_view name) {
    if (name.empty()) return -1;
    for (int i = 0; i < kKeyCount; ++i)
        if (kNames[static_cast<std::size_t>(i)] == name) return i;
    return -1;
}

std::string_view key_name(int index) {
    return index >= 0 && index < kKeyCount ? kNames[static_cast<std::size_t>(index)] : std::string_view{};
}

void KeyEdges::update(const KeyState& before, const KeyState& now) {
    for (std::size_t i = 0; i < pressed.size(); ++i) {
        pressed[i] = now.down[i] && !before.down[i];
        released[i] = !now.down[i] && before.down[i];
    }
}

KeySet bound_keys(const doc::Document& d) {
    KeySet s{};
    for (const doc::Modulator& m : d.modulators) {
        if (m.type != "key") continue;
        if (auto it = m.params.find("key"); it != m.params.end() && it->second.is_string) mark(s, it->second.s);
    }
    for (const doc::Cue& c : d.cues) mark(s, c.key);
    for (const doc::MediaBin& b : d.bins)
        for (const doc::BinSlot& sl : b.slots) mark(s, sl.key);
    for (const doc::Sequencer& q : d.sequencers) {
        for (const doc::SeqLane& l : q.lanes)
            if (l.input == 3) mark(s, l.key);
        for (const doc::SeqPattern& p : q.patterns) mark(s, p.key);
    }
    if (!d.sections.list.empty()) {
        mark(s, d.sections.next_key);
        mark(s, d.sections.prev_key);
    }
    for (const doc::Section& x : d.sections.list) mark(s, x.key);
    return s;
}

int cue_key(const doc::Document& d, std::size_t index, const KeySet& bound) {
    if (index >= d.cues.size()) return -1;
    const doc::Cue& c = d.cues[index];
    if (!c.key.empty()) return key_index(c.key);
    if (index >= 9) return -1;
    const int k = key_index(std::string(1, static_cast<char>('1' + index)));
    return bound[static_cast<std::size_t>(k)] ? -1 : k;
}

void collect_key_bindings(const doc::Document& d, std::vector<KeyBinding>& out) {
    out.clear();
    for (const doc::Modulator& m : d.modulators) {
        if (m.type != "key") continue;
        auto it = m.params.find("key");
        if (it == m.params.end() || !it->second.is_string) continue;
        const int k = key_index(it->second.s);
        if (k < 0) continue;
        std::string label;
        int targets = 0;
        for (const doc::Mapping& mp : d.mappings) {
            if (mp.source != m.id) continue;
            if (targets++ == 0) label = node_name(d, mp.node) + " " + mp.param;
        }
        if (targets == 0) label = m.label;
        else if (targets > 1) label += std::format(" +{}", targets - 1);
        out.push_back({k, BindingKind::Param, m.id, {}, -1, false, std::move(label)});
    }
    const KeySet bound = bound_keys(d);
    for (std::size_t i = 0; i < d.cues.size(); ++i) {
        const int k = cue_key(d, i, bound);
        if (k < 0) continue;
        out.push_back({k, BindingKind::Cue, d.cues[i].id, {}, static_cast<int>(i), d.cues[i].key.empty(), d.cues[i].name});
    }
    for (const doc::MediaBin& b : d.bins)
        for (std::size_t i = 0; i < b.slots.size(); ++i) {
            const int k = key_index(b.slots[i].key);
            if (k < 0) continue;
            const std::string& p = b.slots[i].path;
            const auto slash = p.find_last_of("/\\");
            out.push_back({k, BindingKind::Slot, b.id, {}, static_cast<int>(i), false, slash == std::string::npos ? p : p.substr(slash + 1)});
        }
    for (const doc::Sequencer& q : d.sequencers) {
        for (const doc::SeqLane& l : q.lanes) {
            const int k = l.input == 3 ? key_index(l.key) : -1;
            if (k >= 0) out.push_back({k, BindingKind::Lane, q.id, l.id, -1, false, q.name + " / " + (l.name.empty() ? "Lane" : l.name)});
        }
        for (std::size_t i = 0; i < q.patterns.size(); ++i) {
            const int k = key_index(q.patterns[i].key);
            if (k >= 0) out.push_back({k, BindingKind::Pattern, q.id, {}, static_cast<int>(i), false, q.name + " / " + q.patterns[i].name});
        }
    }
    if (!d.sections.list.empty()) {
        if (const int k = key_index(d.sections.next_key); k >= 0) out.push_back({k, BindingKind::SectionNext, {}, {}, -1, false, "Next section"});
        if (const int k = key_index(d.sections.prev_key); k >= 0) out.push_back({k, BindingKind::SectionPrev, {}, {}, -1, false, "Previous section"});
    }
    for (std::size_t i = 0; i < d.sections.list.size(); ++i) {
        const doc::Section& x = d.sections.list[i];
        if (const int k = key_index(x.key); k >= 0) out.push_back({k, BindingKind::Section, x.id, {}, static_cast<int>(i), false, x.name});
    }
}

} // namespace vjjjj::control
