#include "vjjjj/doc/commands.hpp"
#include "vjjjj/doc/history.hpp"
#include "vjjjj/doc/serialize.hpp"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>

using namespace vjjjj::doc;

namespace {
DocPtr apply(History& h, DocPtr cur, CommandPtr cmd) {
    DocPtr next = h.apply(cur, *cmd);
    return next ? next : cur;
}
} // namespace

TEST_CASE("Edits, undo and redo by snapshots", "[doc]") {
    History h;
    DocPtr d = std::make_shared<Document>();
    const ObjectId a = ObjectId::generate(), b = ObjectId::generate();
    d = apply(h, d, add_node(a, "vjjjj.gen.solid", 0, 0));
    d = apply(h, d, add_node(b, "vjjjj.output", 100, 0));
    d = apply(h, d, connect(a, b, "src"));
    REQUIRE(d->nodes.size() == 2);
    REQUIRE(d->links.size() == 1);
    const auto sv = d->structure_version;

    d = h.undo(d);
    REQUIRE(d->links.empty());
    REQUIRE(d->structure_version > sv); // versions keep increasing so the renderer re-plans
    d = h.redo(d);
    REQUIRE(d->links.size() == 1);

    d = apply(h, d, remove_node(a));
    REQUIRE(d->nodes.size() == 1);
    REQUIRE(d->links.empty()); // links of removed nodes go too
    d = h.undo(d);
    REQUIRE(d->nodes.size() == 2);
    REQUIRE(d->links.size() == 1);
}

TEST_CASE("Slider gestures merge into one undo step", "[doc]") {
    History h;
    DocPtr d = std::make_shared<Document>();
    const ObjectId n = ObjectId::generate();
    d = apply(h, d, add_node(n, "vjjjj.fx.blur", 0, 0));
    for (int i = 1; i <= 10; ++i) d = apply(h, d, set_param(n, "radius", Value::number(static_cast<float>(i)), /*gesture*/ 7));
    REQUIRE(d->find_node(n)->params.at("radius").v[0] == 10.0f);
    d = h.undo(d);
    REQUIRE(d->find_node(n)->params.count("radius") == 0); // whole drag undone at once
}

TEST_CASE("Node moves are not undo steps and survive undo", "[doc]") {
    History h;
    DocPtr d = std::make_shared<Document>();
    const ObjectId n = ObjectId::generate();
    d = apply(h, d, add_node(n, "vjjjj.fx.blur", 0, 0));
    d = apply(h, d, set_param(n, "radius", Value::number(3)));
    d = apply(h, d, set_node_pos(n, 50, 60));
    d = h.undo(d); // undoes the parameter, not the move
    REQUIRE(d->find_node(n)->params.count("radius") == 0);
    REQUIRE(d->find_node(n)->x == 50.0f);
}

TEST_CASE("Clean up moves many nodes as one undo step", "[doc]") {
    History h;
    DocPtr d = std::make_shared<Document>();
    const ObjectId a = ObjectId::generate(), b = ObjectId::generate();
    d = apply(h, d, add_node(a, "vjjjj.gen.solid", 0, 0));
    d = apply(h, d, add_node(b, "vjjjj.output", 100, 0));
    d = apply(h, d, set_node_positions({{a, 10, 20}, {b, 300, 20}, {ObjectId::generate(), 5, 5}}));
    CHECK(d->find_node(a)->x == 10);
    CHECK(d->find_node(b)->x == 300);
    d = h.undo(d);
    CHECK(d->find_node(a)->x == 0);
    CHECK(d->find_node(b)->x == 100);
    CHECK(d->nodes.size() == 2); // undo only moved the nodes back
    d = h.redo(d);
    CHECK(d->find_node(a)->x == 10);
}

TEST_CASE("Fragments carry macro mappings; presets get their own macro, paste shares it", "[doc][fragment]") {
    History h;
    DocPtr d = std::make_shared<Document>();
    const ObjectId fx = ObjectId::generate(), macro = ObjectId::generate();
    d = apply(h, d, add_node(fx, "vjjjj.fx.blur", 0, 0));
    d = apply(h, d, add_modulator(macro, "macro"));
    Mapping mp;
    mp.id = ObjectId::generate();
    mp.source = macro;
    mp.node = fx;
    mp.param = "radius";
    mp.max = 8.0f;
    d = apply(h, d, add_mapping(mp));
    REQUIRE(d->mappings.size() == 1);

    const Fragment f = extract_fragment(*d, {fx});
    REQUIRE(f.mappings.size() == 1);
    REQUIRE(f.modulators.size() == 1);
    // JSON round trip (chain presets are stored this way)
    auto back = fragment_from_json(fragment_to_json(f));
    REQUIRE(back);
    REQUIRE(back->mappings.size() == 1);
    REQUIRE(back->modulators.size() == 1);
    CHECK(back->mappings[0].max == 8.0f);

    // paste: same modulator id -> shared, one new mapping onto the new node
    DocPtr pasted = apply(h, d, insert_fragment(with_new_ids(*back, 50, 50)));
    CHECK(pasted->modulators.size() == 1);
    CHECK(pasted->mappings.size() == 2);
    CHECK(pasted->mappings[1].source == macro);
    CHECK(pasted->mappings[1].node != fx);

    // preset: fresh modulator ids -> its own macro
    DocPtr preset = apply(h, d, insert_fragment(with_new_modulator_ids(with_new_ids(*back, 50, 50))));
    CHECK(preset->modulators.size() == 2);
    CHECK(preset->mappings.size() == 2);
    CHECK(preset->mappings[1].source == preset->modulators[1].id);
}

TEST_CASE("A copied FX chain pastes onto another layer, appended or replacing", "[doc][fragment]") {
    History h;
    DocPtr d = std::make_shared<Document>();
    // layer A: srcA -> blur -> pixelate -> out.a ; layer B: srcB -> kaleido -> out.b
    const ObjectId srcA = ObjectId::generate(), blur = ObjectId::generate(), pix = ObjectId::generate();
    const ObjectId srcB = ObjectId::generate(), kal = ObjectId::generate(), out = ObjectId::generate();
    d = apply(h, d, add_node(srcA, "vjjjj.gen.solid", 0, 0));
    d = apply(h, d, add_node(blur, "vjjjj.fx.blur", 100, 0));
    d = apply(h, d, add_node(pix, "vjjjj.fx.pixelate", 200, 0));
    d = apply(h, d, add_node(srcB, "vjjjj.gen.solid", 0, 200));
    d = apply(h, d, add_node(kal, "vjjjj.fx.kaleido", 100, 200));
    d = apply(h, d, add_node(out, "vjjjj.fx.mix", 300, 100));
    d = apply(h, d, connect(srcA, blur, "src"));
    d = apply(h, d, connect(blur, pix, "src"));
    d = apply(h, d, connect(pix, out, "a"));
    d = apply(h, d, connect(srcB, kal, "src"));
    d = apply(h, d, connect(kal, out, "b"));
    d = apply(h, d, set_param(blur, "radius", Value::number(7)));

    const Fragment copied = *fragment_from_json(fragment_to_json(extract_fragment(*d, {blur, pix})));
    REQUIRE(copied.nodes.size() == 2);
    REQUIRE(copied.links.size() == 1);

    // replace layer B's chain (kaleido) with the copy: srcB -> blur' -> pix' -> out.b
    DocPtr r = apply(h, d, replace_chain({kal}, "src", with_new_ids(copied, 100, 200), "src"));
    CHECK_FALSE(r->find_node(kal));
    CHECK(r->nodes.size() == 7);
    const Link* into_b = r->find_input_link(out, "b");
    REQUIRE(into_b);
    const Node* tail = r->find_node(into_b->from);
    REQUIRE(tail);
    CHECK(tail->type == "vjjjj.fx.pixelate");
    const Link* into_tail = r->find_input_link(tail->id, "src");
    REQUIRE(into_tail);
    const Node* head = r->find_node(into_tail->from);
    REQUIRE(head);
    CHECK(head->type == "vjjjj.fx.blur");
    CHECK(head->params.at("radius").v[0] == 7.0f);
    REQUIRE(r->find_input_link(head->id, "src"));
    CHECK(r->find_input_link(head->id, "src")->from == srcB);
    // layer A untouched
    CHECK(r->find_input_link(out, "a")->from == pix);
    // one undo step brings kaleido back
    r = h.undo(r);
    CHECK(r->find_node(kal));
    CHECK(r->find_input_link(out, "b")->from == kal);
}

TEST_CASE("Connections that would create a cycle are rejected", "[doc]") {
    History h;
    DocPtr d = std::make_shared<Document>();
    const ObjectId a = ObjectId::generate(), b = ObjectId::generate(), c = ObjectId::generate();
    for (ObjectId id : {a, b, c}) d = apply(h, d, add_node(id, "vjjjj.fx.blur", 0, 0));
    d = apply(h, d, connect(a, b, "src"));
    d = apply(h, d, connect(b, c, "src"));
    auto cmd = connect(c, a, "src");
    REQUIRE(h.apply(d, *cmd) == nullptr);
    // Reconnecting an input replaces the old link.
    d = apply(h, d, connect(a, c, "src"));
    REQUIRE(d->links.size() == 2);
}

TEST_CASE("JSON round trip is stable", "[doc][serialize]") {
    Document d = make_default_document();
    d.settings.bpm = 133.5f;
    d.nodes[0].params["path"] = Value::string("media/clip ü.mov");
    d.mappings[0].curve = 3;
    d.mappings[0].smooth = 0.25f;
    d.mappings[0].steps = 4;
    const std::string a = to_json(d);
    auto back = from_json(a);
    REQUIRE(back.has_value());
    REQUIRE(to_json(*back) == a);
    REQUIRE(back->nodes.size() == d.nodes.size());
    REQUIRE(back->mappings.size() == 1);
    REQUIRE(back->mappings[0].curve == 3);
    REQUIRE(back->mappings[0].smooth == 0.25f);
    REQUIRE(back->mappings[0].steps == 4);
    REQUIRE(back->settings.bpm == 133.5f);
    REQUIRE(back->nodes[0].params.at("path").s == "media/clip ü.mov");
}

TEST_CASE("Unknown node types and fields are preserved", "[doc][serialize]") {
    const char* text = R"({
      "format": "vjjjj.project", "schemaVersion": 1, "futureTop": [1, 2],
      "nodes": [ { "id": "00000000000000a7", "type": "vjjjj.future.node", "params": { "x": [1,0,0,0] }, "newField": { "kept": true } } ],
      "links": [], "modulators": [], "mappings": []
    })";
    auto d = from_json(text);
    REQUIRE(d.has_value());
    const std::string out = to_json(*d);
    REQUIRE(out.find("vjjjj.future.node") != std::string::npos);
    REQUIRE(out.find("newField") != std::string::npos);
    REQUIRE(out.find("futureTop") != std::string::npos);
}

TEST_CASE("Invalid and newer projects are rejected with a message", "[doc][serialize]") {
    REQUIRE_FALSE(from_json("not json").has_value());
    REQUIRE_FALSE(from_json(R"({"format":"other"})").has_value());
    auto newer = from_json(R"({"format":"vjjjj.project","schemaVersion":999})");
    REQUIRE_FALSE(newer.has_value());
    REQUIRE(newer.error().find("newer") != std::string::npos);
    REQUIRE_FALSE(from_json(R"({"format":"vjjjj.project","schemaVersion":1,"nodes":[{"id":"zz"}]})").has_value());
}

TEST_CASE("Media paths are stored relative to the project", "[doc][serialize]") {
    REQUIRE(make_stored_path("C:/sets/show.vjjjj", "C:/sets/media/a.mp4") == "media/a.mp4");
    REQUIRE(make_stored_path("C:/sets/show.vjjjj", "D:/other/a.mp4") == "D:/other/a.mp4");
    Document d;
    d.file_path = "C:/sets/show.vjjjj";
    REQUIRE(resolve_media_path(d, "media/a.mp4") == "C:/sets/media/a.mp4");
    REQUIRE(resolve_media_path(d, "D:/x.mp4") == "D:/x.mp4");
}

namespace {
DocPtr chain(History& h, ObjectId a, ObjectId b, ObjectId c) {
    DocPtr d = std::make_shared<const Document>();
    d = apply(h, d, add_node(a, "vjjjj.gen.solid", 0, 0));
    d = apply(h, d, add_node(b, "vjjjj.fx.blur", 200, 0));
    d = apply(h, d, add_node(c, "vjjjj.output", 400, 0));
    d = apply(h, d, connect(a, b, "src"));
    d = apply(h, d, connect(b, c, "src"));
    return d;
}
} // namespace

TEST_CASE("Copy and paste nodes through the clipboard format", "[doc][edit]") {
    History h;
    const ObjectId a = ObjectId::generate(), b = ObjectId::generate(), c = ObjectId::generate();
    DocPtr d = chain(h, a, b, c);
    const Fragment f = extract_fragment(*d, {a, b});
    REQUIRE(f.nodes.size() == 2);
    REQUIRE(f.links.size() == 1); // a->b only; b->c leaves the selection
    auto parsed = fragment_from_json(fragment_to_json(f));
    REQUIRE(parsed.has_value());
    REQUIRE_FALSE(fragment_from_json("ただのテキスト").has_value());
    const Fragment fresh = with_new_ids(*parsed, 1000, 500);
    REQUIRE(fresh.nodes[0].id != a);
    REQUIRE(fresh.nodes[0].x == 1000.0f);
    REQUIRE(fresh.nodes[1].x == 1200.0f);
    REQUIRE(fresh.links[0].from == fresh.nodes[0].id);
    REQUIRE(fresh.links[0].to == fresh.nodes[1].id);
    d = apply(h, d, insert_fragment(fresh));
    REQUIRE(d->nodes.size() == 5);
    REQUIRE(d->links.size() == 3);
    REQUIRE(h.undo_label() == "Paste");
    DocPtr again = h.apply(d, *insert_fragment(fresh)); // same ids twice: rejected
    REQUIRE_FALSE(again);
}

TEST_CASE("Dropping a node on a link splices it in", "[doc][edit]") {
    History h;
    const ObjectId a = ObjectId::generate(), b = ObjectId::generate(), c = ObjectId::generate();
    DocPtr d = chain(h, a, b, c);
    const ObjectId x = ObjectId::generate();
    d = apply(h, d, add_node(x, "vjjjj.fx.color", 300, 100));
    const ObjectId bc = d->find_input_link(c, "src")->id;
    d = apply(h, d, insert_on_link(bc, x, "src"));
    REQUIRE(d->find_input_link(x, "src")->from == b);
    REQUIRE(d->find_input_link(c, "src")->from == x);
    REQUIRE(d->links.size() == 3);
    // Splicing b into x->c would make a cycle (b already feeds x): rejected.
    const ObjectId xc = d->find_input_link(c, "src")->id;
    REQUIRE_FALSE(h.apply(d, *insert_on_link(xc, b, "src")));
    REQUIRE_FALSE(h.apply(d, *insert_on_link(xc, x, "src"))); // a node into its own link
}

TEST_CASE("Dissolve reconnects around the node; cut and bulk bypass", "[doc][edit]") {
    History h;
    const ObjectId a = ObjectId::generate(), b = ObjectId::generate(), c = ObjectId::generate();
    DocPtr d = chain(h, a, b, c);
    d = apply(h, d, dissolve_node(b));
    REQUIRE(d->find_node(b) == nullptr);
    REQUIRE(d->find_input_link(c, "src")->from == a);
    d = h.undo(d);
    REQUIRE(d->find_node(b) != nullptr);
    d = apply(h, d, set_bypass_many({a, b}, true));
    REQUIRE(d->find_node(a)->bypass);
    REQUIRE(d->find_node(b)->bypass);
    d = apply(h, d, remove_links({d->links[0].id, d->links[1].id}));
    REQUIRE(d->links.empty());
}

TEST_CASE("Deck clip lists renumber, keep the active clip and are saved as media paths", "[doc][deck]") {
    History h;
    const ObjectId k = ObjectId::generate();
    DocPtr d = std::make_shared<const Document>();
    d = apply(h, d, add_node(k, "vjjjj.media.deck", 0, 0));
    d = apply(h, d, set_deck_clips(k, {"a.mp4", "b.mp4", "c.mp4"}));
    REQUIRE(deck_clips(*d->find_node(k)) == std::vector<std::string>{"a.mp4", "b.mp4", "c.mp4"});
    d = apply(h, d, trigger_clip(k, 2));
    d = apply(h, d, trigger_clip(k, 1));
    REQUIRE(h.undo_label() == "Trigger clip"); // consecutive triggers: one undo step
    REQUIRE(d->find_node(k)->params.at("active").v[0] == 1.0f);
    d = apply(h, d, set_deck_clips(k, {"b.mp4", "c.mp4"})); // a removed: b stays active
    REQUIRE(d->find_node(k)->params.at("active").v[0] == 0.0f);
    REQUIRE(d->find_node(k)->params.count("clip.2") == 0);
    REQUIRE(is_media_path_key("clip.0"));
    REQUIRE(is_media_path_key("path"));
    REQUIRE_FALSE(is_media_path_key("active"));
}

TEST_CASE("Media bins load clips into decks and round-trip through JSON", "[doc][bin]") {
    History h;
    const ObjectId k = ObjectId::generate();
    DocPtr d = std::make_shared<const Document>();
    d = apply(h, d, add_node(k, "vjjjj.media.deck", 0, 0));
    d = apply(h, d, set_deck_clips(k, {"a.mp4"}));

    // load_clip: an unknown path is appended and played; a known one is re-triggered in place.
    d = apply(h, d, load_clip(k, "b.mp4"));
    REQUIRE(deck_clips(*d->find_node(k)) == std::vector<std::string>{"a.mp4", "b.mp4"});
    REQUIRE(d->find_node(k)->params.at("active").v[0] == 1.0f);
    const float trig = d->find_node(k)->params.at("trigger").v[0];
    d = apply(h, d, load_clip(k, "a.mp4"));
    REQUIRE(deck_clips(*d->find_node(k)).size() == 2);
    REQUIRE(d->find_node(k)->params.at("active").v[0] == 0.0f);
    REQUIRE(d->find_node(k)->params.at("trigger").v[0] > trig);
    d = apply(h, d, load_clip(k, "a.mp4")); // retrigger the playing clip
    REQUIRE(d->find_node(k)->params.at("trigger").v[0] > trig + 1.0f);

    MediaBin b;
    b.id = ObjectId::generate();
    b.name = "Page 1";
    b.target = k;
    b.columns = 6;
    b.slots.resize(3);
    b.slots[0].path = "a.mp4";
    b.slots[2].path = "c.mp4";
    b.slots[2].midi_note = 36;
    b.slots[2].midi_channel = 10;
    b.slots[2].osc_address = "/bin/3";
    d = apply(h, d, add_bin(b));
    REQUIRE(d->find_bin(b.id));
    b.columns = 99; // clamped
    d = apply(h, d, update_bin(b));
    REQUIRE(d->find_bin(b.id)->columns == 32);

    // unknown fields on bins and slots survive a load/save round trip
    std::string text = to_json(*d);
    const auto at = text.find("\"columns\"");
    REQUIRE(at != std::string::npos);
    text.insert(at, "\"futureBinField\": 7, ");
    auto loaded = from_json(text);
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->bins.size() == 1);
    const MediaBin& r = loaded->bins[0];
    REQUIRE(r.target == k);
    REQUIRE(r.columns == 32);
    REQUIRE(r.slots.size() == 3);
    REQUIRE(r.slots[1].path.empty());
    REQUIRE(r.slots[2].midi_note == 36);
    REQUIRE(r.slots[2].midi_channel == 10);
    REQUIRE(r.slots[2].osc_address == "/bin/3");
    REQUIRE(to_json(*loaded).find("futureBinField") != std::string::npos);

    d = apply(h, d, remove_bin(b.id));
    REQUIRE(d->bins.empty());
}

TEST_CASE("A media bin without a target layer saves and loads again", "[doc][bin]") {
    // Regression: the target is written only when set, but loading required it, so a project
    // with such a bin could not be opened again.
    Document d;
    MediaBin b;
    b.id = ObjectId::generate();
    b.name = "Page 1";
    b.slots.resize(1);
    b.slots[0].path = "a.mp4";
    d.bins.push_back(b);
    auto loaded = from_json(to_json(d));
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->bins.size() == 1);
    REQUIRE_FALSE(loaded->bins[0].target.valid());
    REQUIRE(loaded->bins[0].slots[0].path == "a.mp4");
}

TEST_CASE("The music playlist is saved, keeps unknown fields and is one undo step", "[doc][music]") {
    // Files without a playlist stay as they were (no "music" key).
    REQUIRE(to_json(Document{}).find("\"music\"") == std::string::npos);

    std::string text = to_json(Document{});
    text.insert(text.rfind('}'), R"(,"music":{"tracks":["songs/a.mp3","",7,"C:/b.flac"],"volume":0.5,"future":{"x":1}})");
    auto loaded = from_json(text);
    if (!loaded) FAIL(loaded.error());
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->music.tracks == std::vector<std::string>{"songs/a.mp3", "C:/b.flac"});
    REQUIRE(loaded->music.volume == 0.5f);
    auto again = from_json(to_json(*loaded));
    REQUIRE(again.has_value());
    REQUIRE(again->music == loaded->music);
    REQUIRE(to_json(*again).find("\"future\"") != std::string::npos);

    // Relative tracks follow the project like other media.
    Document abs = *loaded;
    abs.file_path = "D:/sets/show.vjjjj";
    make_media_absolute(abs);
    REQUIRE(std::filesystem::path(abs.music.tracks[0]).lexically_normal() == std::filesystem::path("D:/sets/songs/a.mp3").lexically_normal());
    REQUIRE(abs.music.tracks[1] == "C:/b.flac");

    History h;
    DocPtr d = std::make_shared<const Document>();
    Music m;
    m.tracks = {"x.mp3", ""};
    m.volume = 3.0f;
    d = apply(h, d, set_music(m));
    REQUIRE(d->music.tracks == std::vector<std::string>{"x.mp3"}); // empty entries dropped
    REQUIRE(d->music.volume == 1.0f);                             // clamped
    m.tracks = {"x.mp3"};
    m.volume = 0.3f;
    d = apply(h, d, set_music(m, 42));
    m.volume = 0.2f;
    d = apply(h, d, set_music(m, 42)); // the same drag: merged
    REQUIRE(d->music.volume == 0.2f);
    d = h.undo(d);
    REQUIRE(d->music.volume == 1.0f);
    d = h.undo(d);
    REQUIRE(d->music.tracks.empty());
}

TEST_CASE("Key bindings and sections round-trip, keep unknown fields and edit in one undo step", "[doc][keys]") {
    // Files without sections stay as they were (no "sections" key, no key fields).
    const std::string plain = to_json(Document{});
    REQUIRE(plain.find("\"sections\"") == std::string::npos);

    Document d;
    Cue c;
    c.id = ObjectId::generate();
    c.name = "Flash";
    c.key = "J";
    c.momentary = true;
    d.cues.push_back(c);
    MediaBin b;
    b.id = ObjectId::generate();
    b.slots.resize(2);
    b.slots[1].path = "a.mp4";
    b.slots[1].key = "Z";
    d.bins.push_back(b);
    Sequencer q;
    q.id = ObjectId::generate();
    SeqLane l;
    l.id = ObjectId::generate();
    l.input = 3;
    l.key = "Space";
    q.lanes.push_back(l);
    q.patterns.push_back({"A", {}});
    q.patterns[0].key = "P";
    d.sequencers.push_back(q);
    Section s;
    s.id = ObjectId::generate();
    s.name = "Drop";
    s.cue = c.id;
    s.bars = 8;
    s.launch = 16.0;
    s.fade = 0.0;
    s.key = "D";
    d.sections.list.push_back(s);
    d.sections.next_key = "Right";
    d.sections.loop = true;
    std::string text = to_json(d);
    // unknown fields inside sections survive
    const auto at = text.find("\"next_key\"");
    REQUIRE(at != std::string::npos);
    text.insert(at, "\"future\":{\"x\":1},");
    auto loaded = from_json(text);
    if (!loaded) FAIL(loaded.error());
    REQUIRE(loaded->cues[0].key == "J");
    REQUIRE(loaded->cues[0].momentary);
    REQUIRE(loaded->bins[0].slots[1].key == "Z");
    REQUIRE(loaded->sequencers[0].lanes[0].input == 3);
    REQUIRE(loaded->sequencers[0].lanes[0].key == "Space");
    REQUIRE(loaded->sequencers[0].patterns[0].key == "P");
    REQUIRE(loaded->sections.list.size() == 1);
    REQUIRE(loaded->sections.list[0].cue == c.id);
    REQUIRE(loaded->sections.list[0].bars == 8);
    REQUIRE(loaded->sections.list[0].launch == 16.0);
    REQUIRE(loaded->sections.list[0].fade == 0.0);
    REQUIRE(loaded->sections.list[0].key == "D");
    REQUIRE(loaded->sections.next_key == "Right");
    REQUIRE(loaded->sections.prev_key == "Backspace");
    REQUIRE(loaded->sections.loop);
    auto again = from_json(to_json(*loaded));
    REQUIRE(again.has_value());
    REQUIRE(again->sections == loaded->sections);
    REQUIRE(to_json(*again).find("\"future\"") != std::string::npos);

    // A section added together with its look is one undo step.
    History h;
    DocPtr p = std::make_shared<const Document>();
    Cue look;
    look.id = ObjectId::generate();
    look.name = "Build look";
    Sections ss;
    Section build;
    build.id = ObjectId::generate();
    build.name = "Build";
    build.cue = look.id;
    build.bars = 5000; // clamped
    ss.list.push_back(build);
    p = apply(h, p, set_sections(ss, {look}));
    REQUIRE(p->sections.list.size() == 1);
    REQUIRE(p->sections.list[0].bars == 1024);
    REQUIRE(p->cues.size() == 1);
    p = h.undo(p);
    REQUIRE(p->sections.list.empty());
    REQUIRE(p->cues.empty());
}

TEST_CASE("FX chains: insert a chain into a link, append after a host, swap neighbours", "[doc][fx]") {
    History h;
    const ObjectId src = ObjectId::generate(), out = ObjectId::generate();
    DocPtr d = std::make_shared<const Document>();
    d = apply(h, d, add_node(src, "vjjjj.gen.solid", 0, 0));
    d = apply(h, d, add_node(out, "vjjjj.output", 300, 0));
    d = apply(h, d, connect(src, out, "src"));
    const ObjectId link = d->links[0].id;

    Fragment f;
    Node a, b;
    a.id = ObjectId::generate();
    a.type = "vjjjj.fx.rgb_split";
    b.id = ObjectId::generate();
    b.type = "vjjjj.fx.tear";
    f.nodes = {a, b};
    f.links = {{ObjectId::generate(), a.id, b.id, "src"}};
    d = apply(h, d, insert_chain(f, "src", link, {}));
    REQUIRE(h.undo_label() == "Add effect");
    // src -> a -> b -> out
    REQUIRE(d->find_input_link(a.id, "src")->from == src);
    REQUIRE(d->find_input_link(b.id, "src")->from == a.id);
    REQUIRE(d->find_input_link(out, "src")->from == b.id);

    d = apply(h, d, swap_adjacent(a.id, "src", b.id));
    // src -> b -> a -> out
    REQUIRE(d->find_input_link(b.id, "src")->from == src);
    REQUIRE(d->find_input_link(a.id, "src")->from == b.id);
    REQUIRE(d->find_input_link(out, "src")->from == a.id);
    REQUIRE(d->links.size() == 3);

    // append after a host that feeds nothing
    const ObjectId lone = ObjectId::generate();
    d = apply(h, d, add_node(lone, "vjjjj.gen.solid", 0, 200));
    Fragment g;
    Node c;
    c.id = ObjectId::generate();
    c.type = "vjjjj.fx.flash";
    g.nodes = {c};
    d = apply(h, d, insert_chain(g, "src", {}, lone));
    REQUIRE(d->find_input_link(c.id, "src")->from == lone);
}
