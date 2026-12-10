#include "vjjjj/doc/document.hpp"

#include <string>

#include <algorithm>
#include <unordered_set>
#include <utility>

namespace vjjjj::doc {

const Node* Document::find_node(ObjectId id) const {
    auto it = std::find_if(nodes.begin(), nodes.end(), [id](const Node& n) { return n.id == id; });
    return it == nodes.end() ? nullptr : &*it;
}

Node* Document::find_node(ObjectId id) {
    return const_cast<Node*>(std::as_const(*this).find_node(id));
}

const Modulator* Document::find_modulator(ObjectId id) const {
    auto it = std::find_if(modulators.begin(), modulators.end(), [id](const Modulator& m) { return m.id == id; });
    return it == modulators.end() ? nullptr : &*it;
}

Modulator* Document::find_modulator(ObjectId id) {
    return const_cast<Modulator*>(std::as_const(*this).find_modulator(id));
}

std::vector<std::string> deck_clips(const Node& n) {
    std::vector<std::string> out;
    for (int i = 0;; ++i) {
        auto it = n.params.find("clip." + std::to_string(i));
        if (it == n.params.end() || !it->second.is_string) break;
        out.push_back(it->second.s);
    }
    return out;
}

const Cue* Document::find_cue(ObjectId id) const {
    for (const Cue& c : cues) {
        if (c.id == id) return &c;
    }
    return nullptr;
}

const MediaBin* Document::find_bin(ObjectId id) const {
    for (const MediaBin& b : bins) {
        if (b.id == id) return &b;
    }
    return nullptr;
}

const Sequencer* Document::find_sequencer(ObjectId id) const {
    for (const Sequencer& s : sequencers) {
        if (s.id == id) return &s;
    }
    return nullptr;
}

const Link* Document::find_input_link(ObjectId to, const std::string& input) const {
    auto it = std::find_if(links.begin(), links.end(), [&](const Link& l) { return l.to == to && l.to_input == input; });
    return it == links.end() ? nullptr : &*it;
}

const Track* Timeline::find(ObjectId node, const std::string& param, int component) const {
    auto it = std::find_if(tracks.begin(), tracks.end(),
                           [&](const Track& t) { return t.node == node && t.param == param && t.component == component; });
    return it == tracks.end() ? nullptr : &*it;
}

bool Document::reaches(ObjectId from, ObjectId to) const {
    std::vector<ObjectId> stack{from};
    std::unordered_set<ObjectId> seen;
    while (!stack.empty()) {
        const ObjectId cur = stack.back();
        stack.pop_back();
        if (cur == to) {
            return true;
        }
        if (!seen.insert(cur).second) {
            continue;
        }
        for (const Link& l : links) {
            if (l.from == cur) {
                stack.push_back(l.to);
            }
        }
    }
    return false;
}

} // namespace vjjjj::doc
