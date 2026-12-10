#include "vjjjj/doc/commands.hpp"
#include "vjjjj/doc/serialize.hpp"

#include <algorithm>
#include <cmath>

namespace vjjjj::doc {
namespace {

CommandPtr make(std::string label, EditFn fn, std::uint64_t merge = 0, bool undoable = true) {
    auto c = std::make_unique<Command>();
    c->label = std::move(label);
    c->edit = std::move(fn);
    c->merge_key = merge;
    c->undoable = undoable;
    return c;
}

std::uint64_t mix(std::uint64_t a, std::uint64_t b) {
    return (a ^ (b + 0x9E3779B97F4A7C15ULL + (a << 6) + (a >> 2))) | 1;
}

std::uint64_t hash_str(const std::string& s) {
    std::uint64_t h = 1469598103934665603ULL;
    for (unsigned char c : s) {
        h = (h ^ c) * 1099511628211ULL;
    }
    return h;
}

} // namespace

CommandPtr add_node(ObjectId id, std::string type, float x, float y, ParamMap defaults) {
    return make("Add node", [id, type = std::move(type), x, y, defaults = std::move(defaults)](Document& d) {
        if (d.find_node(id)) {
            return false;
        }
        Node n;
        n.id = id;
        n.type = type;
        n.x = x;
        n.y = y;
        n.params = defaults;
        d.nodes.push_back(std::move(n));
        ++d.structure_version;
        return true;
    });
}

CommandPtr remove_node(ObjectId id) {
    return make("Remove node", [id](Document& d) {
        const auto before = d.nodes.size();
        std::erase_if(d.nodes, [id](const Node& n) { return n.id == id; });
        if (d.nodes.size() == before) {
            return false;
        }
        std::erase_if(d.links, [id](const Link& l) { return l.from == id || l.to == id; });
        std::erase_if(d.mappings, [id](const Mapping& m) { return m.node == id; });
        std::erase_if(d.timeline.tracks, [id](const Track& t) { return t.node == id; });
        for (Cue& c : d.cues) std::erase_if(c.values, [id](const CueValue& v) { return v.node == id; });
        ++d.structure_version;
        return true;
    });
}

CommandPtr connect(ObjectId from, ObjectId to, std::string input) {
    return make("Connect", [from, to, input = std::move(input)](Document& d) {
        if (from == to || !d.find_node(from) || !d.find_node(to)) {
            return false;
        }
        if (d.reaches(to, from)) {
            return false; // would create a cycle (feedback is a node, not a cycle)
        }
        std::erase_if(d.links, [&](const Link& l) { return l.to == to && l.to_input == input; });
        d.links.push_back({ObjectId::generate(), from, to, input});
        ++d.structure_version;
        return true;
    });
}

CommandPtr disconnect(ObjectId to, std::string input) {
    return make("Disconnect", [to, input = std::move(input)](Document& d) {
        const auto removed = std::erase_if(d.links, [&](const Link& l) { return l.to == to && l.to_input == input; });
        if (removed == 0) {
            return false;
        }
        ++d.structure_version;
        return true;
    });
}

CommandPtr remove_link(ObjectId link) {
    return make("Remove link", [link](Document& d) {
        if (std::erase_if(d.links, [link](const Link& l) { return l.id == link; }) == 0) {
            return false;
        }
        ++d.structure_version;
        return true;
    });
}

CommandPtr set_param(ObjectId node, std::string key, Value value, std::uint64_t gesture) {
    const std::uint64_t merge = gesture ? mix(mix(node.value, hash_str(key)), gesture) : 0;
    return make("Set parameter", [node, key = std::move(key), value = std::move(value)](Document& d) {
        Node* n = d.find_node(node);
        if (!n) {
            return false;
        }
        auto it = n->params.find(key);
        if (it != n->params.end() && it->second == value) {
            return false;
        }
        n->params[key] = value;
        ++d.value_version;
        return true;
    }, merge);
}

CommandPtr set_node_pos(ObjectId node, float x, float y) {
    // Layout moves are not undo steps: undoing a parameter should not also jump nodes around.
    return make("Move node", [node, x, y](Document& d) {
        Node* n = d.find_node(node);
        if (!n || (n->x == x && n->y == y)) {
            return false;
        }
        n->x = x;
        n->y = y;
        return true;
    }, 0, false);
}

CommandPtr set_node_positions(std::vector<NodePos> positions, std::string label) {
    // Unlike single moves this is an undo step: a whole-graph rearrangement must be reversible.
    auto c = make(std::move(label), [positions = std::move(positions)](Document& d) {
        bool changed = false;
        for (const NodePos& p : positions) {
            Node* n = d.find_node(p.node);
            if (!n || (n->x == p.x && n->y == p.y)) continue;
            n->x = p.x;
            n->y = p.y;
            changed = true;
        }
        return changed;
    });
    c->layout_step = true;
    return c;
}

CommandPtr set_bypass(ObjectId node, bool bypass) {
    return make(bypass ? "Bypass node" : "Enable node", [node, bypass](Document& d) {
        Node* n = d.find_node(node);
        if (!n || n->bypass == bypass) {
            return false;
        }
        n->bypass = bypass;
        ++d.structure_version;
        return true;
    });
}

CommandPtr set_label(ObjectId node, std::string label) {
    return make("Rename node", [node, label = std::move(label)](Document& d) {
        Node* n = d.find_node(node);
        if (!n || n->label == label) {
            return false;
        }
        n->label = label;
        return true;
    });
}

CommandPtr add_modulator(ObjectId id, std::string type, ParamMap params) {
    return make("Add modulator", [id, type = std::move(type), params = std::move(params)](Document& d) {
        if (d.find_modulator(id)) {
            return false;
        }
        Modulator m;
        m.id = id;
        m.type = type;
        m.label = type;
        m.params = params;
        d.modulators.push_back(std::move(m));
        ++d.value_version;
        return true;
    });
}

CommandPtr remove_modulator(ObjectId id) {
    return make("Remove modulator", [id](Document& d) {
        if (std::erase_if(d.modulators, [id](const Modulator& m) { return m.id == id; }) == 0) {
            return false;
        }
        std::erase_if(d.mappings, [id](const Mapping& m) { return m.source == id; });
        ++d.value_version;
        return true;
    });
}

CommandPtr set_modulator_param(ObjectId mod, std::string key, Value value, std::uint64_t gesture) {
    const std::uint64_t merge = gesture ? mix(mix(mod.value, hash_str(key)), gesture) : 0;
    return make("Set modulator parameter", [mod, key = std::move(key), value = std::move(value)](Document& d) {
        Modulator* m = d.find_modulator(mod);
        if (!m) {
            return false;
        }
        if (key == "label") {
            m->label = value.s;
        } else {
            m->params[key] = value;
        }
        ++d.value_version;
        return true;
    }, merge);
}

CommandPtr add_mapping(Mapping m) {
    return make("Add mapping", [m](Document& d) {
        if (!d.find_modulator(m.source) || !d.find_node(m.node)) {
            return false;
        }
        // One mapping per (source, target, component).
        std::erase_if(d.mappings, [&](const Mapping& x) {
            return x.source == m.source && x.node == m.node && x.param == m.param && x.component == m.component;
        });
        d.mappings.push_back(m);
        ++d.value_version;
        return true;
    });
}

CommandPtr update_mapping(Mapping m, std::uint64_t gesture) {
    const std::uint64_t merge = gesture ? mix(m.id.value, gesture) : 0;
    return make("Edit mapping", [m](Document& d) {
        auto it = std::find_if(d.mappings.begin(), d.mappings.end(), [&](const Mapping& x) { return x.id == m.id; });
        if (it == d.mappings.end()) {
            return false;
        }
        *it = m;
        ++d.value_version;
        return true;
    }, merge);
}

CommandPtr remove_mapping(ObjectId id) {
    return make("Remove mapping", [id](Document& d) {
        if (std::erase_if(d.mappings, [id](const Mapping& m) { return m.id == id; }) == 0) {
            return false;
        }
        ++d.value_version;
        return true;
    });
}

namespace {
constexpr double kKeyEpsilon = 1e-4; // beats

Track* find_track(Document& d, ObjectId id) {
    auto it = std::find_if(d.timeline.tracks.begin(), d.timeline.tracks.end(), [id](const Track& t) { return t.id == id; });
    return it == d.timeline.tracks.end() ? nullptr : &*it;
}

void insert_key(Track& t, const Key& k) {
    std::erase_if(t.keys, [&](const Key& x) { return std::abs(x.t - k.t) < kKeyEpsilon; });
    auto pos = std::lower_bound(t.keys.begin(), t.keys.end(), k.t, [](const Key& x, double tt) { return x.t < tt; });
    t.keys.insert(pos, k);
}
} // namespace

CommandPtr add_track(Track track) {
    return make("Add track", [track](Document& d) {
        if (!d.find_node(track.node) || d.timeline.find(track.node, track.param, track.component)) return false;
        Track t = track;
        std::sort(t.keys.begin(), t.keys.end(), [](const Key& a, const Key& b) { return a.t < b.t; });
        d.timeline.tracks.push_back(std::move(t));
        ++d.value_version;
        return true;
    });
}

CommandPtr remove_track(ObjectId track) {
    return make("Remove track", [track](Document& d) {
        if (std::erase_if(d.timeline.tracks, [track](const Track& t) { return t.id == track; }) == 0) return false;
        ++d.value_version;
        return true;
    });
}

CommandPtr set_track_enabled(ObjectId track, bool enabled) {
    return make(enabled ? "Enable track" : "Disable track", [track, enabled](Document& d) {
        Track* t = find_track(d, track);
        if (!t || t->enabled == enabled) return false;
        t->enabled = enabled;
        ++d.value_version;
        return true;
    });
}

CommandPtr set_key(ObjectId track, Key key, std::uint64_t gesture) {
    return make("Set key", [track, key](Document& d) {
        Track* t = find_track(d, track);
        if (!t) return false;
        insert_key(*t, key);
        ++d.value_version;
        return true;
    }, gesture ? mix(track.value, gesture) : 0);
}

CommandPtr move_key(ObjectId track, double from_t, Key key, std::uint64_t gesture) {
    return make("Move key", [track, from_t, key](Document& d) {
        Track* t = find_track(d, track);
        if (!t) return false;
        std::erase_if(t->keys, [&](const Key& x) { return std::abs(x.t - from_t) < kKeyEpsilon; });
        insert_key(*t, key);
        ++d.value_version;
        return true;
    }, gesture ? mix(track.value, gesture) : 0);
}

CommandPtr remove_key(ObjectId track, double t) {
    return make("Delete key", [track, t](Document& d) {
        Track* tr = find_track(d, track);
        if (!tr || std::erase_if(tr->keys, [&](const Key& x) { return std::abs(x.t - t) < kKeyEpsilon; }) == 0) return false;
        ++d.value_version;
        return true;
    });
}

CommandPtr write_keys(std::vector<KeyWrite> writes, std::uint64_t gesture) {
    return make("Record automation", [writes = std::move(writes)](Document& d) {
        bool changed = false;
        for (const KeyWrite& w : writes) {
            if (!d.find_node(w.node)) continue;
            Track* t = nullptr;
            for (Track& tr : d.timeline.tracks) {
                if (tr.node == w.node && tr.param == w.param && tr.component == w.component) t = &tr;
            }
            if (!t) {
                Track nt;
                nt.id = ObjectId::generate();
                nt.node = w.node;
                nt.param = w.param;
                nt.component = w.component;
                d.timeline.tracks.push_back(std::move(nt));
                t = &d.timeline.tracks.back();
            }
            if (w.overwrite_from >= 0.0) {
                std::erase_if(t->keys, [&](const Key& k) { return k.t > w.overwrite_from + kKeyEpsilon && k.t < w.t - kKeyEpsilon; });
            }
            insert_key(*t, {w.t, w.v, Interp::Linear});
            changed = true;
        }
        if (changed) ++d.value_version;
        return changed;
    }, gesture);
}

CommandPtr set_timeline(double length, bool loop) {
    return make("Timeline settings", [length, loop](Document& d) {
        d.timeline.length = std::clamp(length, 0.25, 4096.0);
        d.timeline.loop = loop;
        ++d.value_version;
        return true;
    });
}

CommandPtr add_cue(Cue cue) {
    return make("Store cue", [cue = std::move(cue)](Document& d) {
        if (!cue.id.valid() || d.find_cue(cue.id)) return false;
        d.cues.push_back(cue);
        ++d.value_version;
        return true;
    });
}

CommandPtr remove_cue(ObjectId id) {
    return make("Delete cue", [id](Document& d) {
        const auto before = d.cues.size();
        std::erase_if(d.cues, [id](const Cue& c) { return c.id == id; });
        if (d.cues.size() == before) return false;
        ++d.value_version;
        return true;
    });
}

CommandPtr update_cue(Cue cue, std::uint64_t gesture) {
    const std::uint64_t merge = gesture ? mix(gesture, cue.id.value) : 0;
    return make("Edit cue", [cue = std::move(cue)](Document& d) {
        for (Cue& c : d.cues) {
            if (c.id == cue.id) {
                c = cue;
                c.fade = std::clamp(c.fade, 0.0, 256.0);
                c.quantize = std::clamp(c.quantize, 0.0, 64.0);
                c.midi_note = std::clamp(c.midi_note, -1, 127);
                c.midi_channel = std::clamp(c.midi_channel, 0, 16);
                ++d.value_version;
                return true;
            }
        }
        return false;
    }, merge);
}

CommandPtr move_cue(ObjectId id, int new_index) {
    return make("Reorder cues", [id, new_index](Document& d) {
        auto it = std::find_if(d.cues.begin(), d.cues.end(), [id](const Cue& c) { return c.id == id; });
        if (it == d.cues.end()) return false;
        Cue c = std::move(*it);
        d.cues.erase(it);
        const auto at = static_cast<std::size_t>(std::clamp(new_index, 0, static_cast<int>(d.cues.size())));
        d.cues.insert(d.cues.begin() + static_cast<std::ptrdiff_t>(at), std::move(c));
        ++d.value_version;
        return true;
    });
}

CommandPtr recall_cue(ObjectId id) {
    return make("Recall cue", [id](Document& d) {
        const Cue* cue = d.find_cue(id);
        if (!cue) return false;
        bool changed = false;
        for (const CueValue& v : cue->values) {
            Node* n = d.find_node(v.node);
            if (!n) continue;
            auto it = n->params.find(v.param);
            if (it != n->params.end() && it->second == v.value) continue;
            n->params[v.param] = v.value;
            changed = true;
        }
        if (changed) ++d.value_version;
        return changed;
    });
}

Fragment extract_fragment(const Document& d, const std::vector<ObjectId>& ids) {
    Fragment f;
    auto selected = [&](ObjectId id) { return std::find(ids.begin(), ids.end(), id) != ids.end(); };
    for (const Node& n : d.nodes) {
        if (!selected(n.id)) continue;
        Node c = n;
        for (auto& [key, value] : c.params) {
            if (is_media_path_key(key) && value.is_string && !value.s.empty()) value.s = resolve_media_path(d, value.s);
        }
        f.nodes.push_back(std::move(c));
    }
    for (const Link& l : d.links) {
        if (selected(l.from) && selected(l.to)) f.links.push_back(l);
    }
    for (const Mapping& m : d.mappings) {
        if (!selected(m.node)) continue;
        f.mappings.push_back(m);
        const bool have = std::any_of(f.modulators.begin(), f.modulators.end(), [&](const Modulator& x) { return x.id == m.source; });
        if (have) continue;
        for (const Modulator& mod : d.modulators)
            if (mod.id == m.source) f.modulators.push_back(mod);
    }
    return f;
}

Fragment with_new_modulator_ids(Fragment f) {
    for (Modulator& m : f.modulators) {
        const ObjectId fresh = ObjectId::generate();
        for (Mapping& mp : f.mappings)
            if (mp.source == m.id) mp.source = fresh;
        m.id = fresh;
    }
    return f;
}

namespace {
// Modulators and mappings of an inserted fragment (node ids already fresh).
void add_fragment_modulation(Document& d, const Fragment& f) {
    for (const Modulator& m : f.modulators) {
        const bool exists = std::any_of(d.modulators.begin(), d.modulators.end(), [&](const Modulator& x) { return x.id == m.id; });
        if (!exists) d.modulators.push_back(m);
    }
    for (const Mapping& m : f.mappings)
        if (d.find_node(m.node)) d.mappings.push_back(m);
}
} // namespace

Fragment with_new_ids(Fragment f, float x, float y) {
    if (f.nodes.empty()) return f;
    float min_x = f.nodes[0].x, min_y = f.nodes[0].y;
    for (const Node& n : f.nodes) {
        min_x = std::min(min_x, n.x);
        min_y = std::min(min_y, n.y);
    }
    std::vector<std::pair<ObjectId, ObjectId>> remap;
    for (Node& n : f.nodes) {
        const ObjectId fresh = ObjectId::generate();
        remap.emplace_back(n.id, fresh);
        n.id = fresh;
        n.x = n.x - min_x + x;
        n.y = n.y - min_y + y;
    }
    auto map = [&](ObjectId old) {
        for (const auto& [a, b] : remap)
            if (a == old) return b;
        return ObjectId{};
    };
    for (Link& l : f.links) {
        l.id = ObjectId::generate();
        l.from = map(l.from);
        l.to = map(l.to);
    }
    std::erase_if(f.links, [](const Link& l) { return !l.from.valid() || !l.to.valid(); });
    for (Mapping& m : f.mappings) {
        m.id = ObjectId::generate();
        m.node = map(m.node);
    }
    std::erase_if(f.mappings, [](const Mapping& m) { return !m.node.valid(); });
    return f;
}

CommandPtr insert_fragment(Fragment f, std::string label) {
    return make(std::move(label), [f = std::move(f)](Document& d) {
        if (f.nodes.empty()) return false;
        for (const Node& n : f.nodes)
            if (d.find_node(n.id)) return false; // ids must be fresh (with_new_ids)
        d.nodes.insert(d.nodes.end(), f.nodes.begin(), f.nodes.end());
        d.links.insert(d.links.end(), f.links.begin(), f.links.end());
        add_fragment_modulation(d, f);
        ++d.structure_version;
        return true;
    });
}

CommandPtr insert_on_link(ObjectId link_id, ObjectId node, std::string input) {
    return make("Insert node", [link_id, node, input = std::move(input)](Document& d) {
        auto it = std::find_if(d.links.begin(), d.links.end(), [&](const Link& l) { return l.id == link_id; });
        if (it == d.links.end() || !d.find_node(node)) return false;
        const Link l = *it;
        if (l.from == node || l.to == node) return false;
        // node must not already feed `from` (the splice would close a cycle)
        if (d.reaches(node, l.from)) return false;
        d.links.erase(it);
        std::erase_if(d.links, [&](const Link& x) { return x.to == node && x.to_input == input; });
        d.links.push_back({ObjectId::generate(), l.from, node, input});
        if (d.reaches(l.to, node)) return false; // whole edit is discarded (copy-on-write)
        d.links.push_back({ObjectId::generate(), node, l.to, l.to_input});
        ++d.structure_version;
        return true;
    });
}

CommandPtr insert_chain(Fragment chain, std::string head_input, ObjectId link_id, ObjectId host, std::string label) {
    return make(std::move(label), [f = std::move(chain), head_input = std::move(head_input), link_id, host](Document& d) {
        if (f.nodes.empty()) return false;
        for (const Node& n : f.nodes)
            if (d.find_node(n.id)) return false;
        // head: no incoming link inside the fragment; tail: no outgoing one
        auto has_in = [&](ObjectId id) { return std::any_of(f.links.begin(), f.links.end(), [&](const Link& l) { return l.to == id; }); };
        auto has_out = [&](ObjectId id) { return std::any_of(f.links.begin(), f.links.end(), [&](const Link& l) { return l.from == id; }); };
        ObjectId head, tail;
        for (const Node& n : f.nodes) {
            if (!has_in(n.id) && !head.valid()) head = n.id;
            if (!has_out(n.id) && !tail.valid()) tail = n.id;
        }
        if (!head.valid() || !tail.valid()) return false;
        d.nodes.insert(d.nodes.end(), f.nodes.begin(), f.nodes.end());
        d.links.insert(d.links.end(), f.links.begin(), f.links.end());
        add_fragment_modulation(d, f);
        auto it = std::find_if(d.links.begin(), d.links.end(), [&](const Link& l) { return l.id == link_id; });
        if (it != d.links.end()) {
            const Link l = *it;
            d.links.erase(it);
            d.links.push_back({ObjectId::generate(), l.from, head, head_input});
            d.links.push_back({ObjectId::generate(), tail, l.to, l.to_input});
        } else if (d.find_node(host)) {
            d.links.push_back({ObjectId::generate(), host, head, head_input});
        }
        ++d.structure_version;
        return true;
    });
}

CommandPtr replace_chain(std::vector<ObjectId> old, std::string old_head_input, Fragment chain, std::string head_input, std::string label) {
    return make(std::move(label), [old = std::move(old), old_head_input = std::move(old_head_input), f = std::move(chain),
                                   head_input = std::move(head_input)](Document& d) {
        if (old.empty() || f.nodes.empty()) return false;
        for (const Node& n : f.nodes)
            if (d.find_node(n.id)) return false;
        for (ObjectId id : old)
            if (!d.find_node(id)) return false;
        auto has_in = [&](ObjectId id) { return std::any_of(f.links.begin(), f.links.end(), [&](const Link& l) { return l.to == id; }); };
        auto has_out = [&](ObjectId id) { return std::any_of(f.links.begin(), f.links.end(), [&](const Link& l) { return l.from == id; }); };
        ObjectId head, tail;
        for (const Node& n : f.nodes) {
            if (!has_in(n.id) && !head.valid()) head = n.id;
            if (!has_out(n.id) && !tail.valid()) tail = n.id;
        }
        if (!head.valid() || !tail.valid()) return false;
        // what fed the old chain, and what the old chain fed
        ObjectId feeder;
        for (const Link& l : d.links)
            if (l.to == old.front() && l.to_input == old_head_input) feeder = l.from;
        std::vector<Link> outs;
        for (const Link& l : d.links)
            if (l.from == old.back()) outs.push_back(l);
        auto is_old = [&](ObjectId id) { return std::find(old.begin(), old.end(), id) != old.end(); };
        std::erase_if(d.nodes, [&](const Node& n) { return is_old(n.id); });
        std::erase_if(d.links, [&](const Link& l) { return is_old(l.from) || is_old(l.to); });
        std::erase_if(d.mappings, [&](const Mapping& m) { return is_old(m.node); });
        std::erase_if(d.timeline.tracks, [&](const Track& t) { return is_old(t.node); });
        for (Cue& c : d.cues) std::erase_if(c.values, [&](const CueValue& v) { return is_old(v.node); });
        d.nodes.insert(d.nodes.end(), f.nodes.begin(), f.nodes.end());
        d.links.insert(d.links.end(), f.links.begin(), f.links.end());
        add_fragment_modulation(d, f);
        if (feeder.valid()) d.links.push_back({ObjectId::generate(), feeder, head, head_input});
        for (const Link& l : outs) d.links.push_back({ObjectId::generate(), tail, l.to, l.to_input});
        ++d.structure_version;
        return true;
    });
}

CommandPtr swap_adjacent(ObjectId a, std::string a_input, ObjectId b) {
    return make("Reorder effects", [a, a_input = std::move(a_input), b](Document& d) {
        auto ab = std::find_if(d.links.begin(), d.links.end(), [&](const Link& l) { return l.from == a && l.to == b; });
        auto pa = std::find_if(d.links.begin(), d.links.end(), [&](const Link& l) { return l.to == a && l.to_input == a_input; });
        if (ab == d.links.end() || pa == d.links.end()) return false;
        const std::string b_input = ab->to_input;
        for (Link& l : d.links) {
            if (l.from == b && l.id != ab->id) l.from = a; // b's consumers now get a
        }
        pa->to = b;
        pa->to_input = b_input;
        ab->from = b;
        ab->to = a;
        ab->to_input = a_input;
        ++d.structure_version;
        return true;
    });
}

CommandPtr dissolve_node(ObjectId id) {
    return make("Dissolve node", [id](Document& d) {
        if (!d.find_node(id)) return false;
        ObjectId source;
        for (const Link& l : d.links) {
            if (l.to == id) {
                source = l.from;
                break;
            }
        }
        std::vector<Link> outgoing;
        for (const Link& l : d.links)
            if (l.from == id) outgoing.push_back(l);
        std::erase_if(d.nodes, [id](const Node& n) { return n.id == id; });
        std::erase_if(d.links, [id](const Link& l) { return l.from == id || l.to == id; });
        std::erase_if(d.mappings, [id](const Mapping& m) { return m.node == id; });
        std::erase_if(d.timeline.tracks, [id](const Track& t) { return t.node == id; });
        for (Cue& c : d.cues) std::erase_if(c.values, [id](const CueValue& v) { return v.node == id; });
        if (source.valid()) {
            for (const Link& o : outgoing) {
                if (o.to != source) d.links.push_back({ObjectId::generate(), source, o.to, o.to_input});
            }
        }
        ++d.structure_version;
        return true;
    });
}

CommandPtr remove_links(std::vector<ObjectId> ids) {
    return make("Cut links", [ids = std::move(ids)](Document& d) {
        const auto before = d.links.size();
        std::erase_if(d.links, [&](const Link& l) { return std::find(ids.begin(), ids.end(), l.id) != ids.end(); });
        if (d.links.size() == before) return false;
        ++d.structure_version;
        return true;
    });
}

CommandPtr set_bypass_many(std::vector<ObjectId> ids, bool bypass) {
    return make(bypass ? "Bypass" : "Enable", [ids = std::move(ids), bypass](Document& d) {
        bool changed = false;
        for (Node& n : d.nodes) {
            if (std::find(ids.begin(), ids.end(), n.id) != ids.end() && n.bypass != bypass) {
                n.bypass = bypass;
                changed = true;
            }
        }
        if (changed) ++d.structure_version;
        return changed;
    });
}

CommandPtr set_deck_clips(ObjectId deck, std::vector<std::string> clips) {
    return make("Edit clips", [deck, clips = std::move(clips)](Document& d) {
        Node* n = d.find_node(deck);
        if (!n) return false;
        const std::vector<std::string> before = deck_clips(*n);
        if (before == clips) return false;
        int active = 0;
        if (auto it = n->params.find("active"); it != n->params.end()) active = static_cast<int>(std::lround(it->second.v[0]));
        // keep the active clip selected if it is still in the list
        if (active >= 0 && active < static_cast<int>(before.size())) {
            auto f = std::find(clips.begin(), clips.end(), before[static_cast<std::size_t>(active)]);
            if (f != clips.end()) active = static_cast<int>(f - clips.begin());
        }
        std::erase_if(n->params, [](const auto& kv) { return is_clip_key(kv.first); });
        for (std::size_t i = 0; i < clips.size(); ++i) n->params["clip." + std::to_string(i)] = Value::string(clips[i]);
        active = std::clamp(active, 0, std::max(0, static_cast<int>(clips.size()) - 1));
        n->params["active"] = Value::number(static_cast<float>(active));
        ++d.value_version;
        return true;
    });
}

CommandPtr trigger_clip(ObjectId deck, int index) {
    return make("Trigger clip", [deck, index](Document& d) {
        Node* n = d.find_node(deck);
        if (!n || index < 0) return false;
        n->params["active"] = Value::number(static_cast<float>(index));
        n->params["trigger"] = Value::number(n->params.count("trigger") ? n->params["trigger"].v[0] + 1.0f : 1.0f);
        ++d.value_version;
        return true;
    }, mix(deck.value, 0x434C4950 /* "CLIP" */));
}

CommandPtr load_clip(ObjectId deck, std::string path) {
    return make("Trigger clip", [deck, path = std::move(path)](Document& d) {
        Node* n = d.find_node(deck);
        if (!n || path.empty()) return false;
        const std::string want = resolve_media_path(d, path);
        const std::vector<std::string> list = deck_clips(*n);
        int index = -1;
        for (std::size_t i = 0; i < list.size(); ++i) {
            if (list[i] == path || resolve_media_path(d, list[i]) == want) {
                index = static_cast<int>(i);
                break;
            }
        }
        if (index < 0) {
            index = static_cast<int>(list.size());
            n->params["clip." + std::to_string(index)] = Value::string(path);
        }
        n->params["active"] = Value::number(static_cast<float>(index));
        n->params["trigger"] = Value::number(n->params.count("trigger") ? n->params["trigger"].v[0] + 1.0f : 1.0f);
        ++d.value_version;
        return true;
    }, mix(deck.value, 0x434C4950 /* "CLIP" */));
}

namespace {
void clamp_sequencer(Sequencer& s) {
    s.steps = std::clamp(s.steps, 1, 64);
    s.division = std::clamp(s.division, 0.25f, 16.0f);
    s.swing = std::clamp(s.swing, 0.0f, 0.75f);
    if (s.lanes.size() > 32) s.lanes.resize(32);
    if (s.patterns.empty()) {
        SeqPattern first;
        first.name = "A";
        s.patterns.push_back(std::move(first));
    }
    if (s.patterns.size() > 16) s.patterns.resize(16);
    s.active = std::clamp(s.active, 0, static_cast<int>(s.patterns.size()) - 1);
    for (SeqLane& l : s.lanes) {
        l.kind = std::clamp(l.kind, 0, 2);
        l.attack = std::clamp(l.attack, 0.0f, 16.0f);
        l.hold = std::clamp(l.hold, 0.0f, 16.0f);
        l.release = std::clamp(l.release, 0.0f, 16.0f);
        l.pool = std::clamp(l.pool, 1, 16);
        l.input = std::clamp(l.input, 0, 2);
        l.midi_note = std::clamp(l.midi_note, -1, 127);
        l.midi_channel = std::clamp(l.midi_channel, 0, 16);
    }
    for (SeqPattern& p : s.patterns) {
        if (p.cells.size() > s.lanes.size()) p.cells.resize(s.lanes.size());
        for (auto& lane : p.cells) {
            if (lane.size() > 64) lane.resize(64);
            for (SeqCell& c : lane) {
                c.probability = std::clamp(c.probability, 0.0f, 1.0f);
                c.velocity = std::clamp(c.velocity, 0.0f, 1.0f);
                c.ratchet = std::clamp(c.ratchet, 1, 4);
            }
        }
    }
}

bool is_seq_modulator_of(const Modulator& m, ObjectId seq) {
    if (m.type != "seq") return false;
    auto it = m.params.find("sequencer");
    return it != m.params.end() && it->second.is_string && it->second.s == seq.to_hex();
}
} // namespace

CommandPtr add_sequencer(Sequencer s) {
    return make("Add sequencer", [s = std::move(s)](Document& d) {
        if (!s.id.valid() || d.find_sequencer(s.id)) return false;
        Sequencer x = s; // the command may be applied more than once (redo): never move from the capture
        clamp_sequencer(x);
        d.sequencers.push_back(std::move(x));
        ++d.value_version;
        return true;
    });
}

CommandPtr update_sequencer(Sequencer s, std::uint64_t gesture) {
    const std::uint64_t merge = gesture ? mix(gesture, s.id.value) : 0;
    return make("Edit sequencer", [s0 = std::move(s)](Document& d) {
        Sequencer s = s0;
        clamp_sequencer(s);
        for (Sequencer& x : d.sequencers) {
            if (x.id != s.id) continue;
            if (x == s) return false;
            // lanes that disappeared take their modulators and mappings with them
            std::vector<ObjectId> gone;
            for (const SeqLane& l : x.lanes)
                if (std::none_of(s.lanes.begin(), s.lanes.end(), [&](const SeqLane& n) { return n.id == l.id; })) gone.push_back(l.id);
            for (ObjectId lane : gone) {
                std::vector<ObjectId> mods;
                for (const Modulator& m : d.modulators) {
                    auto it = m.params.find("lane");
                    if (is_seq_modulator_of(m, s.id) && it != m.params.end() && it->second.s == lane.to_hex()) mods.push_back(m.id);
                }
                for (ObjectId mid : mods) {
                    std::erase_if(d.mappings, [mid](const Mapping& mp) { return mp.source == mid; });
                    std::erase_if(d.modulators, [mid](const Modulator& m) { return m.id == mid; });
                }
            }
            x = std::move(s);
            ++d.value_version;
            return true;
        }
        return false;
    }, merge);
}

CommandPtr remove_sequencer(ObjectId id) {
    return make("Delete sequencer", [id](Document& d) {
        const auto before = d.sequencers.size();
        std::erase_if(d.sequencers, [id](const Sequencer& s) { return s.id == id; });
        if (d.sequencers.size() == before) return false;
        std::vector<ObjectId> mods;
        for (const Modulator& m : d.modulators)
            if (is_seq_modulator_of(m, id)) mods.push_back(m.id);
        std::erase_if(d.mappings, [&](const Mapping& mp) { return std::find(mods.begin(), mods.end(), mp.source) != mods.end(); });
        std::erase_if(d.modulators, [&](const Modulator& m) { return std::find(mods.begin(), mods.end(), m.id) != mods.end(); });
        ++d.value_version;
        return true;
    });
}

namespace {
void clamp_bin(MediaBin& b) {
    b.columns = std::clamp(b.columns, 1, 32);
    if (b.slots.size() > 1024) b.slots.resize(1024);
    for (BinSlot& s : b.slots) {
        s.midi_note = std::clamp(s.midi_note, -1, 127);
        s.midi_channel = std::clamp(s.midi_channel, 0, 16);
    }
}
} // namespace

CommandPtr set_music(Music m, std::uint64_t gesture) {
    m.volume = std::clamp(m.volume, 0.0f, 1.0f);
    std::erase_if(m.tracks, [](const std::string& t) { return t.empty(); });
    return make("Edit playlist", [m = std::move(m)](Document& d) {
        if (d.music == m) return false;
        d.music = m;
        ++d.value_version;
        return true;
    }, gesture ? mix(gesture, 0x6d75736963ULL) : 0);
}

CommandPtr set_sections(Sections s, std::vector<Cue> new_cues, std::uint64_t gesture) {
    for (Section& x : s.list) {
        x.bars = std::clamp(x.bars, 0, 1024);
        x.launch = std::clamp(x.launch, 0.0, 64.0);
        x.fade = std::min(x.fade, 256.0);
    }
    return make("Edit sections", [s = std::move(s), new_cues = std::move(new_cues)](Document& d) {
        if (d.sections == s && new_cues.empty()) return false;
        d.sections = s;
        for (const Cue& c : new_cues)
            if (c.id.valid() && !d.find_cue(c.id)) d.cues.push_back(c);
        ++d.value_version;
        return true;
    }, gesture ? mix(gesture, 0x73656374ULL) : 0);
}

CommandPtr add_bin(MediaBin bin) {
    return make("Add media bin page", [bin = std::move(bin)](Document& d) mutable {
        if (!bin.id.valid() || d.find_bin(bin.id)) return false;
        clamp_bin(bin);
        d.bins.push_back(bin);
        ++d.value_version;
        return true;
    });
}

CommandPtr remove_bin(ObjectId id) {
    return make("Delete media bin page", [id](Document& d) {
        const auto before = d.bins.size();
        std::erase_if(d.bins, [id](const MediaBin& b) { return b.id == id; });
        if (d.bins.size() == before) return false;
        ++d.value_version;
        return true;
    });
}

CommandPtr update_bin(MediaBin bin, std::uint64_t gesture) {
    const std::uint64_t merge = gesture ? mix(gesture, bin.id.value) : 0;
    return make("Edit media bin", [bin = std::move(bin)](Document& d) mutable {
        clamp_bin(bin);
        for (MediaBin& b : d.bins) {
            if (b.id == bin.id) {
                if (b == bin) return false;
                b = bin;
                ++d.value_version;
                return true;
            }
        }
        return false;
    }, merge);
}

CommandPtr move_bin(ObjectId id, int new_index) {
    return make("Reorder media bin pages", [id, new_index](Document& d) {
        auto it = std::find_if(d.bins.begin(), d.bins.end(), [id](const MediaBin& b) { return b.id == id; });
        if (it == d.bins.end()) return false;
        MediaBin b = std::move(*it);
        d.bins.erase(it);
        const auto at = static_cast<std::size_t>(std::clamp(new_index, 0, static_cast<int>(d.bins.size())));
        d.bins.insert(d.bins.begin() + static_cast<std::ptrdiff_t>(at), std::move(b));
        ++d.value_version;
        return true;
    });
}

CommandPtr set_settings(Settings s) {
    return make("Project settings", [s](Document& d) {
        const bool size_changed = s.width != d.settings.width || s.height != d.settings.height;
        d.settings = s;
        d.settings.width = std::clamp(s.width, 16u, 8192u);
        d.settings.height = std::clamp(s.height, 16u, 8192u);
        if (size_changed) {
            ++d.structure_version;
        }
        ++d.value_version;
        return true;
    });
}

CommandPtr set_bpm(float bpm) {
    return make("Set BPM", [bpm](Document& d) {
        d.settings.bpm = std::clamp(bpm, 20.0f, 400.0f);
        ++d.value_version;
        return true;
    }, 0x42504d /* "BPM": consecutive tempo edits merge */);
}

CommandPtr undo() {
    auto c = std::make_unique<Command>();
    c->kind = Command::Kind::Undo;
    c->label = "Undo";
    return c;
}

CommandPtr redo() {
    auto c = std::make_unique<Command>();
    c->kind = Command::Kind::Redo;
    c->label = "Redo";
    return c;
}

CommandPtr replace_document(std::shared_ptr<Document> doc, std::string label) {
    auto c = std::make_unique<Command>();
    c->kind = Command::Kind::Replace;
    c->label = std::move(label);
    c->replacement = std::move(doc);
    return c;
}

CommandPtr save(std::string path) {
    auto c = std::make_unique<Command>();
    c->kind = Command::Kind::Save;
    c->label = "Save";
    c->path = std::move(path);
    return c;
}

CommandPtr load(std::string path) {
    auto c = std::make_unique<Command>();
    c->kind = Command::Kind::Load;
    c->label = "Open project";
    c->path = std::move(path);
    return c;
}

Document make_default_document() {
    Document d;
    auto node = [&](const char* type, float x, float y, ParamMap p = {}) {
        Node n;
        n.id = ObjectId::generate();
        n.type = type;
        n.x = x;
        n.y = y;
        n.params = std::move(p);
        d.nodes.push_back(n);
        return n.id;
    };
    const ObjectId grad = node("vjjjj.gen.gradient", 0, 0);
    const ObjectId noise = node("vjjjj.gen.noise", 0, 220);
    const ObjectId blend = node("vjjjj.mix.blend", 280, 100, {{"mode", Value::number(3)}, {"opacity", Value::number(0.6f)}});
    const ObjectId fb = node("vjjjj.fx.feedback", 520, 100);
    const ObjectId out = node("vjjjj.output", 760, 100);
    auto link = [&](ObjectId a, ObjectId b, const char* in) { d.links.push_back({ObjectId::generate(), a, b, in}); };
    link(grad, blend, "a");
    link(noise, blend, "b");
    link(blend, fb, "src");
    link(fb, out, "src");

    Modulator lfo;
    lfo.id = ObjectId::generate();
    lfo.type = "lfo";
    lfo.label = "LFO 1";
    lfo.params["rate"] = Value::number(0.25f);
    d.modulators.push_back(lfo);
    d.mappings.push_back({ObjectId::generate(), lfo.id, fb, "rotate", 0, -0.02f, 0.02f, MapMode::Replace});
    return d;
}

} // namespace vjjjj::doc
