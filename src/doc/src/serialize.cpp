#include "vjjjj/doc/serialize.hpp"

#include <nlohmann/json.hpp>

#include <windows.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>
#include <vector>

namespace vjjjj::doc {
namespace {

using nlohmann::json;
namespace fs = std::filesystem;

fs::path utf8_path(const std::string& s) {
    return fs::path(std::u8string(s.begin(), s.end()));
}
std::string path_utf8(const fs::path& p) {
    const std::u8string u = p.generic_u8string();
    return std::string(u.begin(), u.end());
}

json value_to_json(const Value& v) {
    if (v.is_string) {
        return v.s;
    }
    return json::array({v.v[0], v.v[1], v.v[2], v.v[3]});
}

Value value_from_json(const json& j) {
    if (j.is_string()) {
        return Value::string(j.get<std::string>());
    }
    Value v;
    if (j.is_number()) {
        v.v[0] = j.get<float>();
    } else if (j.is_boolean()) {
        v.v[0] = j.get<bool>() ? 1.0f : 0.0f;
    } else if (j.is_array()) {
        for (std::size_t i = 0; i < 4 && i < j.size(); ++i) {
            v.v[i] = j[i].get<float>();
        }
    }
    return v;
}

json params_to_json(const ParamMap& p) {
    json o = json::object();
    for (const auto& [k, v] : p) {
        o[k] = value_to_json(v);
    }
    return o;
}

ParamMap params_from_json(const json& j) {
    ParamMap p;
    if (j.is_object()) {
        for (const auto& [k, v] : j.items()) {
            p[k] = value_from_json(v);
        }
    }
    return p;
}

std::string id_str(ObjectId id) {
    return id.to_hex();
}

ObjectId id_from(const json& j, const char* key) {
    if (!j.contains(key) || !j[key].is_string()) {
        throw std::runtime_error(std::string("missing id field '") + key + "'");
    }
    auto id = ObjectId::from_hex(j[key].get<std::string>());
    if (!id) {
        throw std::runtime_error(std::string("invalid id in '") + key + "'");
    }
    return *id;
}

// Fields we understand; everything else in the object is kept in extra_json.
json extract_extra(const json& obj, std::initializer_list<const char*> known) {
    json extra = json::object();
    for (const auto& [k, v] : obj.items()) {
        bool is_known = false;
        for (const char* kk : known) {
            if (k == kk) {
                is_known = true;
                break;
            }
        }
        if (!is_known) {
            extra[k] = v;
        }
    }
    return extra;
}

void merge_extra(json& obj, const std::string& extra) {
    if (extra.empty()) {
        return;
    }
    const json e = json::parse(extra, nullptr, false);
    if (e.is_object()) {
        for (const auto& [k, v] : e.items()) {
            if (!obj.contains(k)) {
                obj[k] = v;
            }
        }
    }
}

// Migrations: index i upgrades schema i+1 -> i+2. Empty while only schema 1 exists.
const std::vector<std::function<void(json&)>> kMigrations = {};

std::wstring widen(const std::string& s) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}


json node_to_json(const Node& n) {
    json o = {{"id", id_str(n.id)}, {"type", n.type}, {"typeVersion", n.type_version}, {"label", n.label},
              {"pos", {n.x, n.y}}, {"bypass", n.bypass}, {"params", params_to_json(n.params)}};
    merge_extra(o, n.extra_json);
    return o;
}

Node node_from_json(const json& o) {
    Node n;
    n.id = id_from(o, "id");
    n.type = o.value("type", std::string());
    n.type_version = o.value("typeVersion", 1);
    n.label = o.value("label", std::string());
    if (o.contains("pos") && o["pos"].is_array() && o["pos"].size() == 2) {
        n.x = o["pos"][0].get<float>();
        n.y = o["pos"][1].get<float>();
    }
    n.bypass = o.value("bypass", false);
    n.params = params_from_json(o.value("params", json::object()));
    const json extra = extract_extra(o, {"id", "type", "typeVersion", "label", "pos", "bypass", "params"});
    if (!extra.empty()) {
        n.extra_json = extra.dump();
    }
    return n;
}

json link_to_json(const Link& l) {
    return {{"id", id_str(l.id)}, {"from", id_str(l.from)}, {"to", id_str(l.to)}, {"input", l.to_input}};
}

Link link_from_json(const json& o) {
    return {id_from(o, "id"), id_from(o, "from"), id_from(o, "to"), o.value("input", std::string("src"))};
}

} // namespace

static json modulator_to_json(const Modulator& m) {
    return {{"id", id_str(m.id)}, {"type", m.type}, {"label", m.label}, {"params", params_to_json(m.params)}};
}

static Modulator modulator_from_json(const json& o) {
    Modulator m;
    m.id = id_from(o, "id");
    m.type = o.value("type", std::string());
    m.label = o.value("label", m.type);
    m.params = params_from_json(o.value("params", json::object()));
    return m;
}

static json mapping_to_json(const Mapping& m) {
    json o = {{"id", id_str(m.id)}, {"source", id_str(m.source)}, {"node", id_str(m.node)}, {"param", m.param},
              {"component", m.component}, {"range", {m.min, m.max}}, {"mode", static_cast<int>(m.mode)}};
    if (m.curve != 0) o["curve"] = m.curve;
    if (m.smooth > 0.0f) o["smooth"] = m.smooth;
    if (m.steps > 1) o["steps"] = m.steps;
    return o;
}

static Mapping mapping_from_json(const json& o) {
    Mapping m;
    m.id = id_from(o, "id");
    m.source = id_from(o, "source");
    m.node = id_from(o, "node");
    m.param = o.value("param", std::string());
    m.component = o.value("component", 0);
    if (o.contains("range") && o["range"].is_array() && o["range"].size() == 2) {
        m.min = o["range"][0].get<float>();
        m.max = o["range"][1].get<float>();
    }
    m.mode = static_cast<MapMode>(std::clamp(o.value("mode", 0), 0, 2));
    m.curve = std::clamp(o.value("curve", 0), 0, 3);
    m.smooth = std::max(0.0f, o.value("smooth", 0.0f));
    m.steps = std::clamp(o.value("steps", 0), 0, 256);
    return m;
}

std::string fragment_to_json(const Fragment& f) {
    json j;
    j["format"] = "vjjjj.nodes";
    j["schemaVersion"] = kSchemaVersion;
    json nodes = json::array();
    for (const Node& n : f.nodes) nodes.push_back(node_to_json(n));
    json links = json::array();
    for (const Link& l : f.links) links.push_back(link_to_json(l));
    j["nodes"] = std::move(nodes);
    j["links"] = std::move(links);
    if (!f.modulators.empty()) {
        json mods = json::array();
        for (const Modulator& m : f.modulators) mods.push_back(modulator_to_json(m));
        j["modulators"] = std::move(mods);
    }
    if (!f.mappings.empty()) {
        json maps = json::array();
        for (const Mapping& m : f.mappings) maps.push_back(mapping_to_json(m));
        j["mappings"] = std::move(maps);
    }
    return j.dump();
}

std::expected<Fragment, std::string> fragment_from_json(std::string_view text) {
    json j = json::parse(text, nullptr, false);
    if (j.is_discarded() || !j.is_object() || j.value("format", std::string()) != "vjjjj.nodes") {
        return std::unexpected("clipboard does not contain VJJJJ nodes");
    }
    if (j.value("schemaVersion", 0) > kSchemaVersion) return std::unexpected("nodes were copied from a newer VJJJJ");
    try {
        Fragment f;
        for (const json& o : j.value("nodes", json::array())) f.nodes.push_back(node_from_json(o));
        for (const json& o : j.value("links", json::array())) f.links.push_back(link_from_json(o));
        for (const json& o : j.value("modulators", json::array())) f.modulators.push_back(modulator_from_json(o));
        for (const json& o : j.value("mappings", json::array())) f.mappings.push_back(mapping_from_json(o));
        return f;
    } catch (const std::exception& e) {
        return std::unexpected(std::string("invalid node data: ") + e.what());
    }
}


std::string to_json(const Document& d) {
    json j;
    j["format"] = "vjjjj.project";
    j["schemaVersion"] = kSchemaVersion;
    j["settings"] = {{"canvas", {d.settings.width, d.settings.height}},
                     {"fps", d.settings.fps},
                     {"bpm", d.settings.bpm},
                     {"oscPort", d.settings.osc_port},
                     {"flashGuard", {{"mode", d.settings.flash_guard == 0 ? "off" : d.settings.flash_guard == 2 ? "limit" : "warn"},
                                     {"limit", d.settings.flash_limit}}}};
    json nodes = json::array();
    for (const Node& n : d.nodes) nodes.push_back(node_to_json(n));
    j["nodes"] = std::move(nodes);
    json links = json::array();
    for (const Link& l : d.links) {
        links.push_back(link_to_json(l));
    }
    j["links"] = std::move(links);
    json mods = json::array();
    for (const Modulator& m : d.modulators) mods.push_back(modulator_to_json(m));
    j["modulators"] = std::move(mods);
    json maps = json::array();
    for (const Mapping& m : d.mappings) maps.push_back(mapping_to_json(m));
    j["mappings"] = std::move(maps);
    json tracks = json::array();
    for (const Track& t : d.timeline.tracks) {
        json keys = json::array();
        for (const Key& k : t.keys) keys.push_back({k.t, k.v, static_cast<int>(k.interp)});
        tracks.push_back({{"id", id_str(t.id)}, {"node", id_str(t.node)}, {"param", t.param}, {"component", t.component},
                          {"enabled", t.enabled}, {"keys", std::move(keys)}});
    }
    j["timeline"] = {{"length", d.timeline.length}, {"loop", d.timeline.loop}, {"tracks", std::move(tracks)}};
    json cues = json::array();
    for (const Cue& c : d.cues) {
        json values = json::array();
        for (const CueValue& v : c.values) {
            json o = {{"node", id_str(v.node)}, {"param", v.param}, {"value", value_to_json(v.value)}};
            if (v.snap) o["snap"] = true;
            values.push_back(std::move(o));
        }
        json o = {{"id", id_str(c.id)}, {"name", c.name}, {"fade", c.fade}, {"quantize", c.quantize}, {"values", std::move(values)}};
        if (c.midi_note >= 0) o["midi"] = {{"note", c.midi_note}, {"channel", c.midi_channel}};
        if (!c.osc_address.empty()) o["osc"] = c.osc_address;
        if (!c.key.empty()) o["key"] = c.key;
        if (c.momentary) o["momentary"] = true;
        merge_extra(o, c.extra_json);
        cues.push_back(std::move(o));
    }
    j["cues"] = std::move(cues);
    json bins = json::array();
    for (const MediaBin& b : d.bins) {
        json slots = json::array();
        for (const BinSlot& sl : b.slots) {
            json o = {{"path", sl.path}};
            if (sl.midi_note >= 0) o["midi"] = {{"note", sl.midi_note}, {"channel", sl.midi_channel}};
            if (!sl.osc_address.empty()) o["osc"] = sl.osc_address;
            if (!sl.key.empty()) o["key"] = sl.key;
            merge_extra(o, sl.extra_json);
            slots.push_back(std::move(o));
        }
        json o = {{"id", id_str(b.id)}, {"name", b.name}, {"columns", b.columns}, {"slots", std::move(slots)}};
        if (b.target.valid()) o["target"] = id_str(b.target);
        merge_extra(o, b.extra_json);
        bins.push_back(std::move(o));
    }
    j["bins"] = std::move(bins);
    if (!(d.music == Music{})) { // older files stay byte-identical when nothing is set
        json m = {{"tracks", d.music.tracks}, {"volume", d.music.volume}};
        merge_extra(m, d.music.extra_json);
        j["music"] = std::move(m);
    }
    if (!(d.sections == Sections{})) { // older files stay byte-identical when nothing is set
        json list = json::array();
        for (const Section& s : d.sections.list) {
            json o = {{"id", id_str(s.id)}, {"name", s.name}, {"bars", s.bars}, {"launch", s.launch}, {"fade", s.fade}};
            if (s.cue.valid()) o["cue"] = id_str(s.cue);
            if (!s.key.empty()) o["key"] = s.key;
            merge_extra(o, s.extra_json);
            list.push_back(std::move(o));
        }
        json o = {{"list", std::move(list)}, {"next_key", d.sections.next_key}, {"prev_key", d.sections.prev_key},
                  {"auto", d.sections.auto_advance}, {"loop", d.sections.loop}};
        merge_extra(o, d.sections.extra_json);
        j["sections"] = std::move(o);
    }
    json seqs = json::array();
    for (const Sequencer& s : d.sequencers) {
        json lanes = json::array();
        for (const SeqLane& l : s.lanes) {
            json o = {{"id", id_str(l.id)}, {"name", l.name}, {"kind", l.kind == 1 ? "pool" : l.kind == 2 ? "trigger" : "gate"},
                      {"envelope", {l.attack, l.hold, l.release}}, {"pool", l.pool}};
            if (l.input == 1) o["input"] = {{"midi", {{"note", l.midi_note}, {"channel", l.midi_channel}}}};
            if (l.input == 2) o["input"] = "onset";
            if (l.input == 3) o["input"] = {{"key", l.key}};
            merge_extra(o, l.extra_json);
            lanes.push_back(std::move(o));
        }
        json pats = json::array();
        for (const SeqPattern& p : s.patterns) {
            json cells = json::array();
            for (const auto& lane : p.cells) {
                json row = json::array();
                for (const SeqCell& c : lane) {
                    if (!c.on && c.probability == 1.0f && c.velocity == 1.0f && c.ratchet == 1) { row.push_back(0); continue; }
                    row.push_back({{"on", c.on}, {"p", c.probability}, {"v", c.velocity}, {"r", c.ratchet}});
                }
                cells.push_back(std::move(row));
            }
            json po = {{"name", p.name}, {"cells", std::move(cells)}};
            if (p.midi_note >= 0) po["midi"] = {{"note", p.midi_note}, {"channel", p.midi_channel}};
            if (!p.key.empty()) po["key"] = p.key;
            pats.push_back(std::move(po));
        }
        json o = {{"id", id_str(s.id)}, {"name", s.name}, {"steps", s.steps}, {"division", s.division}, {"swing", s.swing},
                  {"seed", s.seed}, {"playing", s.playing}, {"active", s.active}, {"lanes", std::move(lanes)}, {"patterns", std::move(pats)}};
        merge_extra(o, s.extra_json);
        seqs.push_back(std::move(o));
    }
    j["sequencers"] = std::move(seqs);
    merge_extra(j, d.extra_json);
    return j.dump(2);
}

std::expected<Document, std::string> from_json(std::string_view text) {
    json j = json::parse(text, nullptr, false);
    if (j.is_discarded() || !j.is_object()) {
        return std::unexpected("not a valid JSON document");
    }
    if (j.value("format", std::string()) != "vjjjj.project") {
        return std::unexpected("not a VJJJJ project (missing \"format\": \"vjjjj.project\")");
    }
    int version = j.value("schemaVersion", 0);
    if (version < 1) {
        return std::unexpected("missing or invalid schemaVersion");
    }
    if (version > kSchemaVersion) {
        return std::unexpected("project was written by a newer VJJJJ (schema " + std::to_string(version) +
                               "); opening newer files is not supported yet");
    }
    while (version < kSchemaVersion) {
        kMigrations[static_cast<std::size_t>(version - 1)](j);
        ++version;
    }

    try {
        Document d;
        if (j.contains("settings")) {
            const json& s = j["settings"];
            if (s.contains("canvas") && s["canvas"].is_array() && s["canvas"].size() == 2) {
                d.settings.width = s["canvas"][0].get<std::uint32_t>();
                d.settings.height = s["canvas"][1].get<std::uint32_t>();
            }
            d.settings.fps = s.value("fps", 60.0);
            d.settings.bpm = s.value("bpm", 120.0f);
            d.settings.osc_port = s.value("oscPort", static_cast<std::uint16_t>(9000));
            if (s.contains("flashGuard") && s["flashGuard"].is_object()) {
                const std::string mode = s["flashGuard"].value("mode", std::string("warn"));
                d.settings.flash_guard = mode == "off" ? 0 : mode == "limit" ? 2 : 1;
                d.settings.flash_limit = std::clamp(s["flashGuard"].value("limit", 3.0f), 0.5f, 30.0f);
            }
        }
        for (const json& o : j.value("nodes", json::array())) d.nodes.push_back(node_from_json(o));
        for (const json& o : j.value("links", json::array())) {
            d.links.push_back(link_from_json(o));
        }
        for (const json& o : j.value("modulators", json::array())) d.modulators.push_back(modulator_from_json(o));
        for (const json& o : j.value("mappings", json::array())) d.mappings.push_back(mapping_from_json(o));
        if (j.contains("timeline") && j["timeline"].is_object()) {
            const json& tl = j["timeline"];
            d.timeline.length = tl.value("length", 16.0);
            d.timeline.loop = tl.value("loop", true);
            for (const json& o : tl.value("tracks", json::array())) {
                Track t;
                t.id = id_from(o, "id");
                t.node = id_from(o, "node");
                t.param = o.value("param", std::string());
                t.component = o.value("component", 0);
                t.enabled = o.value("enabled", true);
                for (const json& k : o.value("keys", json::array())) {
                    if (!k.is_array() || k.size() < 2) continue;
                    Key key;
                    key.t = k[0].get<double>();
                    key.v = k[1].get<float>();
                    if (k.size() > 2) key.interp = static_cast<Interp>(std::clamp(k[2].get<int>(), 0, 2));
                    t.keys.push_back(key);
                }
                std::sort(t.keys.begin(), t.keys.end(), [](const Key& a, const Key& b) { return a.t < b.t; });
                d.timeline.tracks.push_back(std::move(t));
            }
        }
        for (const json& o : j.value("cues", json::array())) {
            if (!o.is_object()) continue;
            Cue c;
            c.id = id_from(o, "id");
            if (!c.id.valid()) continue;
            c.name = o.value("name", std::string());
            c.fade = std::clamp(o.value("fade", 2.0), 0.0, 256.0);
            c.quantize = std::clamp(o.value("quantize", 1.0), 0.0, 64.0);
            if (o.contains("midi") && o["midi"].is_object()) {
                c.midi_note = std::clamp(o["midi"].value("note", -1), -1, 127);
                c.midi_channel = std::clamp(o["midi"].value("channel", 0), 0, 16);
            }
            c.osc_address = o.value("osc", std::string());
            c.key = o.value("key", std::string());
            c.momentary = o.value("momentary", false);
            for (const json& v : o.value("values", json::array())) {
                if (!v.is_object() || !v.contains("value")) continue;
                CueValue cv;
                cv.node = id_from(v, "node");
                cv.param = v.value("param", std::string());
                cv.value = value_from_json(v["value"]);
                cv.snap = v.value("snap", false);
                c.values.push_back(std::move(cv));
            }
            const json extra = extract_extra(o, {"id", "name", "fade", "quantize", "midi", "osc", "key", "momentary", "values"});
            if (!extra.empty()) c.extra_json = extra.dump();
            d.cues.push_back(std::move(c));
        }
        for (const json& o : j.value("bins", json::array())) {
            if (!o.is_object()) continue;
            MediaBin b;
            b.id = id_from(o, "id");
            if (!b.id.valid()) continue;
            b.name = o.value("name", std::string());
            if (o.contains("target")) b.target = id_from(o, "target"); // optional: written only when set
            b.columns = std::clamp(o.value("columns", 8), 1, 32);
            for (const json& so : o.value("slots", json::array())) {
                BinSlot sl;
                if (so.is_object()) {
                    sl.path = so.value("path", std::string());
                    if (so.contains("midi") && so["midi"].is_object()) {
                        sl.midi_note = std::clamp(so["midi"].value("note", -1), -1, 127);
                        sl.midi_channel = std::clamp(so["midi"].value("channel", 0), 0, 16);
                    }
                    sl.osc_address = so.value("osc", std::string());
                    sl.key = so.value("key", std::string());
                    const json extra = extract_extra(so, {"path", "midi", "osc", "key"});
                    if (!extra.empty()) sl.extra_json = extra.dump();
                }
                b.slots.push_back(std::move(sl));
            }
            const json extra = extract_extra(o, {"id", "name", "target", "columns", "slots"});
            if (!extra.empty()) b.extra_json = extra.dump();
            d.bins.push_back(std::move(b));
        }
        if (const auto it = j.find("music"); it != j.end() && it->is_object()) {
            const json& o = *it;
            for (const json& t : o.value("tracks", json::array()))
                if (t.is_string() && !t.get<std::string>().empty()) d.music.tracks.push_back(t.get<std::string>());
            d.music.volume = std::clamp(o.value("volume", 0.8f), 0.0f, 1.0f);
            const json extra = extract_extra(o, {"tracks", "volume"});
            if (!extra.empty()) d.music.extra_json = extra.dump();
        }
        if (const auto it = j.find("sections"); it != j.end() && it->is_object()) {
            const json& o = *it;
            for (const json& so : o.value("list", json::array())) {
                if (!so.is_object()) continue;
                Section s;
                s.id = id_from(so, "id");
                if (!s.id.valid()) continue;
                s.name = so.value("name", std::string());
                if (so.contains("cue")) s.cue = id_from(so, "cue");
                s.bars = std::clamp(so.value("bars", 0), 0, 1024);
                s.launch = std::clamp(so.value("launch", 4.0), 0.0, 64.0);
                s.fade = std::min(so.value("fade", -1.0), 256.0);
                s.key = so.value("key", std::string());
                const json extra = extract_extra(so, {"id", "name", "cue", "bars", "launch", "fade", "key"});
                if (!extra.empty()) s.extra_json = extra.dump();
                d.sections.list.push_back(std::move(s));
            }
            d.sections.next_key = o.value("next_key", std::string("Space"));
            d.sections.prev_key = o.value("prev_key", std::string("Backspace"));
            d.sections.auto_advance = o.value("auto", true);
            d.sections.loop = o.value("loop", false);
            const json extra = extract_extra(o, {"list", "next_key", "prev_key", "auto", "loop"});
            if (!extra.empty()) d.sections.extra_json = extra.dump();
        }
        for (const json& o : j.value("sequencers", json::array())) {
            if (!o.is_object()) continue;
            Sequencer s;
            s.id = id_from(o, "id");
            if (!s.id.valid()) continue;
            s.name = o.value("name", std::string());
            s.steps = std::clamp(o.value("steps", 16), 1, 64);
            s.division = std::clamp(o.value("division", 4.0f), 0.25f, 16.0f);
            s.swing = std::clamp(o.value("swing", 0.0f), 0.0f, 0.75f);
            s.seed = o.value("seed", 1u);
            s.playing = o.value("playing", true);
            s.active = o.value("active", 0);
            for (const json& lo : o.value("lanes", json::array())) {
                if (!lo.is_object()) continue;
                SeqLane l;
                l.id = id_from(lo, "id");
                l.name = lo.value("name", std::string());
                const std::string kind = lo.value("kind", std::string("gate"));
                l.kind = kind == "pool" ? 1 : kind == "trigger" ? 2 : 0;
                if (lo.contains("envelope") && lo["envelope"].is_array() && lo["envelope"].size() == 3) {
                    l.attack = lo["envelope"][0].get<float>();
                    l.hold = lo["envelope"][1].get<float>();
                    l.release = lo["envelope"][2].get<float>();
                }
                l.pool = lo.value("pool", 1);
                if (lo.contains("input")) {
                    const json& in = lo["input"];
                    if (in.is_string() && in.get<std::string>() == "onset") l.input = 2;
                    if (in.is_object() && in.contains("key") && in["key"].is_string()) {
                        l.input = 3;
                        l.key = in["key"].get<std::string>();
                    }
                    if (in.is_object() && in.contains("midi") && in["midi"].is_object()) {
                        l.input = 1;
                        l.midi_note = in["midi"].value("note", -1);
                        l.midi_channel = in["midi"].value("channel", 0);
                    }
                }
                const json extra = extract_extra(lo, {"id", "name", "kind", "envelope", "pool", "input"});
                if (!extra.empty()) l.extra_json = extra.dump();
                s.lanes.push_back(std::move(l));
            }
            for (const json& po : o.value("patterns", json::array())) {
                if (!po.is_object()) continue;
                SeqPattern p;
                p.name = po.value("name", std::string());
                if (po.contains("midi") && po["midi"].is_object()) {
                    p.midi_note = std::clamp(po["midi"].value("note", -1), -1, 127);
                    p.midi_channel = std::clamp(po["midi"].value("channel", 0), 0, 16);
                }
                p.key = po.value("key", std::string());
                for (const json& row : po.value("cells", json::array())) {
                    std::vector<SeqCell> cells;
                    if (row.is_array())
                        for (const json& c : row) {
                            SeqCell cell;
                            if (c.is_object()) {
                                cell.on = c.value("on", false);
                                cell.probability = c.value("p", 1.0f);
                                cell.velocity = c.value("v", 1.0f);
                                cell.ratchet = c.value("r", 1);
                            } else if (c.is_number()) {
                                cell.on = c.get<int>() != 0;
                            }
                            cells.push_back(cell);
                        }
                    p.cells.push_back(std::move(cells));
                }
                s.patterns.push_back(std::move(p));
            }
            if (s.patterns.empty()) s.patterns.push_back({"A", {}});
            s.active = std::clamp(s.active, 0, static_cast<int>(s.patterns.size()) - 1);
            const json extra = extract_extra(o, {"id", "name", "steps", "division", "swing", "seed", "playing", "active", "lanes", "patterns"});
            if (!extra.empty()) s.extra_json = extra.dump();
            d.sequencers.push_back(std::move(s));
        }
        const json extra = extract_extra(j, {"format", "schemaVersion", "settings", "nodes", "links", "modulators", "mappings", "timeline", "cues", "bins", "sequencers", "music", "sections"});
        if (!extra.empty()) {
            d.extra_json = extra.dump();
        }
        return d;
    } catch (const std::exception& e) {
        return std::unexpected(std::string("invalid project: ") + e.what());
    }
}

std::expected<void, std::string> save_file(const Document& doc, const std::string& path) {
    const std::string text = to_json(doc);
    const fs::path target = utf8_path(path);
    fs::path tmp = target;
    tmp += ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) {
            return std::unexpected("cannot write " + path_utf8(tmp));
        }
        f.write(text.data(), static_cast<std::streamsize>(text.size()));
        f.flush();
        if (!f) {
            return std::unexpected("write failed: " + path_utf8(tmp));
        }
    }
    if (!MoveFileExW(tmp.wstring().c_str(), target.wstring().c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        return std::unexpected("cannot replace " + path + " (error " + std::to_string(GetLastError()) + ")");
    }
    return {};
}

std::expected<Document, std::string> load_file(const std::string& path) {
    std::ifstream f(utf8_path(path), std::ios::binary);
    if (!f) {
        return std::unexpected("cannot open " + path);
    }
    std::stringstream ss;
    ss << f.rdbuf();
    auto d = from_json(ss.str());
    if (d) {
        d->file_path = path;
    }
    return d;
}

std::string resolve_media_path(const Document& doc, const std::string& stored) {
    if (stored.empty()) {
        return stored;
    }
    const fs::path p = utf8_path(stored);
    if (p.is_absolute() || doc.file_path.empty()) {
        return stored;
    }
    return path_utf8((utf8_path(doc.file_path).parent_path() / p).lexically_normal());
}

void make_media_absolute(Document& doc) {
    const Document& view = doc;
    for (Node& n : doc.nodes)
        for (auto& [key, value] : n.params)
            if (is_media_path_key(key) && value.is_string && !value.s.empty()) value.s = resolve_media_path(view, value.s);
    for (MediaBin& b : doc.bins)
        for (BinSlot& s : b.slots)
            if (!s.path.empty()) s.path = resolve_media_path(view, s.path);
    for (std::string& t : doc.music.tracks) t = resolve_media_path(view, t);
}

std::string make_stored_path(const std::string& project_path, const std::string& absolute) {
    if (project_path.empty() || absolute.empty()) {
        return absolute;
    }
    const fs::path base = utf8_path(project_path).parent_path();
    const fs::path abs = utf8_path(absolute);
    if (base.root_name() != abs.root_name()) {
        return absolute; // different drive: keep absolute
    }
    const fs::path rel = abs.lexically_relative(base);
    return rel.empty() ? absolute : path_utf8(rel);
}

} // namespace vjjjj::doc
