// Keyboard control and sections (ADR-044): key table, key modulators, lane keys, default cue keys,
// the binding list, momentary cues and the section player.
#include "vjjjj/control/cues.hpp"
#include "vjjjj/control/keys.hpp"
#include "vjjjj/control/midi.hpp"
#include "vjjjj/control/modulation.hpp"
#include "vjjjj/control/sections.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <memory>

using namespace vjjjj;
using Catch::Approx;

namespace {

control::KeyState held(std::initializer_list<const char*> names) {
    control::KeyState k;
    for (const char* n : names) k.down[static_cast<std::size_t>(control::key_index(n))] = true;
    return k;
}

doc::Modulator key_mod(const char* key, int mode, float attack, float release) {
    doc::Modulator m;
    m.id = doc::ObjectId::generate();
    m.type = "key";
    m.label = "k";
    m.params["key"] = doc::Value::string(key);
    m.params["mode"] = doc::Value::number(static_cast<float>(mode));
    m.params["attack"] = doc::Value::number(attack);
    m.params["release"] = doc::Value::number(release);
    return m;
}

doc::Cue make_cue(doc::ObjectId node, float amount, double fade) {
    doc::Cue c;
    c.id = doc::ObjectId::generate();
    c.name = "cue";
    c.fade = fade;
    c.quantize = 0.0;
    c.values.push_back({node, "amount", doc::Value::number(amount), false});
    c.values.push_back({node, "mode", doc::Value::number(5.0f), true});
    return c;
}

} // namespace

TEST_CASE("Bindable keys have stable names; GUI keys are not bindable", "[keys]") {
    REQUIRE(control::key_names().size() == static_cast<std::size_t>(control::kKeyCount));
    for (int i = 0; i < control::kKeyCount; ++i) {
        REQUIRE_FALSE(control::key_name(i).empty());
        REQUIRE(control::key_index(control::key_name(i)) == i); // names are unique
    }
    REQUIRE(control::key_index("J") >= 0);
    REQUIRE(control::key_index("Space") >= 0);
    REQUIRE(control::key_index("NumEnter") >= 0);
    for (const char* reserved : {"Tab", "Esc", "F1", "F12", "", "j"}) REQUIRE(control::key_index(reserved) == -1);
    REQUIRE(control::key_name(-1).empty());
    REQUIRE(control::key_name(control::kKeyCount).empty());

    control::KeyEdges e;
    e.update(held({"A"}), held({"B"}));
    REQUIRE(e.was_pressed("B"));
    REQUIRE_FALSE(e.was_pressed("A"));
    REQUIRE(e.was_released(control::key_index("A")));
}

TEST_CASE("Key modulators: hold, toggle and one-shot with attack and release in seconds", "[keys][modulation]") {
    doc::Document d;
    const doc::Modulator hold = key_mod("J", 0, 0.0f, 0.5f);
    const doc::Modulator toggle = key_mod("K", 1, 0.0f, 0.0f);
    const doc::Modulator shot = key_mod("L", 2, 0.1f, 0.2f);
    d.modulators = {hold, toggle, shot};
    control::Modulation m;
    control::KeyState keys;
    double t = 0.0;
    const auto step = [&](double dt, const control::KeyState& k) {
        keys = k;
        t += dt;
        m.evaluate(d, {t, t * 2.0}, {nullptr, nullptr, nullptr, &keys});
    };
    step(0.0, {});
    REQUIRE(m.value(hold.id) == 0.0f);

    step(0.1, held({"J", "K", "L"}));
    REQUIRE(m.value(hold.id) == 1.0f);   // no attack: at once
    REQUIRE(m.value(toggle.id) == 1.0f); // switched on
    REQUIRE(m.value(shot.id) == Approx(1.0f).margin(1e-5)); // 0.1 s attack: full after one 0.1 s step
    step(0.1, held({"J", "K", "L"}));
    REQUIRE(m.value(toggle.id) == 1.0f);
    REQUIRE(m.value(shot.id) == Approx(0.5f)); // one-shot decays while still held
    step(0.1, {});
    REQUIRE(m.value(hold.id) == Approx(0.8f)); // 0.5 s release
    REQUIRE(m.value(toggle.id) == 1.0f);       // stays on after release
    REQUIRE(m.value(shot.id) == Approx(0.0f).margin(1e-5));
    step(0.1, held({"K"}));
    REQUIRE(m.value(toggle.id) == 0.0f); // second press: off
    step(1.0, {});
    REQUIRE(m.value(hold.id) == 0.0f);

    // No key state (offline render, tests): modulators rest at 0.
    m.evaluate(d, {t + 0.1, 0.0}, {});
    REQUIRE(m.value(hold.id) == 0.0f);
}

TEST_CASE("A sequencer lane can be hit from a computer key", "[keys][sequencer]") {
    doc::Document d;
    doc::Sequencer s;
    s.id = doc::ObjectId::generate();
    s.playing = false;
    doc::SeqLane l;
    l.id = doc::ObjectId::generate();
    l.kind = 0;
    l.attack = 0.0f;
    l.hold = 1.0f;
    l.release = 0.0f;
    l.input = 3;
    l.key = "Space";
    s.lanes.push_back(l);
    s.patterns.push_back({"A", {}});
    d.sequencers.push_back(s);
    control::Modulation m;
    control::KeyState keys;
    m.evaluate(d, {0.0, 1.0}, {nullptr, nullptr, nullptr, &keys});
    REQUIRE(m.lane_value(l.id) == 0.0f);
    keys = held({"Space"});
    m.evaluate(d, {0.02, 1.01}, {nullptr, nullptr, nullptr, &keys});
    REQUIRE(m.lane_value(l.id) > 0.9f);
}

TEST_CASE("Cue keys: own key, else 1-9 unless that number is learned elsewhere; binding list", "[keys]") {
    doc::Document d;
    for (int i = 0; i < 11; ++i) {
        doc::Cue c;
        c.id = doc::ObjectId::generate();
        c.name = "c" + std::to_string(i);
        d.cues.push_back(c);
    }
    d.cues[4].key = "Q";
    control::KeySet bound = control::bound_keys(d);
    REQUIRE(control::cue_key(d, 0, bound) == control::key_index("1"));
    REQUIRE(control::cue_key(d, 4, bound) == control::key_index("Q"));
    REQUIRE(control::cue_key(d, 9, bound) == -1); // only the first nine get a number
    REQUIRE(control::cue_key(d, 11, bound) == -1);

    // Learning "2" for a parameter takes the default away from cue 2.
    d.modulators.push_back(key_mod("2", 0, 0, 0));
    doc::Node n;
    n.id = doc::ObjectId::generate();
    n.type = "vjjjj.fx.pixel_sort";
    d.nodes.push_back(n);
    d.mappings.push_back({doc::ObjectId::generate(), d.modulators[0].id, n.id, "mix", 0, 0.0f, 1.0f, doc::MapMode::Replace});
    bound = control::bound_keys(d);
    REQUIRE(control::cue_key(d, 1, bound) == -1);

    doc::MediaBin b;
    b.id = doc::ObjectId::generate();
    b.slots.resize(3);
    b.slots[2].path = "clips/a.mp4";
    b.slots[2].key = "Z";
    d.bins.push_back(b);
    doc::Section sec;
    sec.id = doc::ObjectId::generate();
    sec.name = "Drop";
    sec.key = "D";
    d.sections.list.push_back(sec);
    std::vector<control::KeyBinding> list;
    control::collect_key_bindings(d, list);
    const auto find = [&](const char* key) {
        return std::find_if(list.begin(), list.end(), [&](const control::KeyBinding& k) { return k.key == control::key_index(key); });
    };
    REQUIRE(find("2")->kind == control::BindingKind::Param);
    REQUIRE(find("2")->label == "pixel_sort mix");
    REQUIRE(find("1")->kind == control::BindingKind::Cue);
    REQUIRE(find("1")->by_default);
    REQUIRE_FALSE(find("Q")->by_default);
    REQUIRE(find("Z")->kind == control::BindingKind::Slot);
    REQUIRE(find("Z")->label == "a.mp4");
    REQUIRE(find("D")->kind == control::BindingKind::Section);
    REQUIRE(find("Space")->kind == control::BindingKind::SectionNext); // default Next key, once sections exist
    REQUIRE(find("Backspace")->kind == control::BindingKind::SectionPrev);
}

TEST_CASE("Momentary cues fade in while held and back out on release without touching the document", "[keys][cues]") {
    const doc::ObjectId node = doc::ObjectId::generate();
    doc::ParamMap base{{"amount", doc::Value::number(2.0f)}, {"mode", doc::Value::number(1.0f)}};
    const doc::Cue c = make_cue(node, 10.0f, 2.0);
    control::CueFlash f;
    f.press(c, 4.0);
    f.update(4.0);
    doc::ParamMap m = base;
    f.apply(node, m);
    REQUIRE(m["amount"].v[0] == 2.0f); // fade starts at 0
    f.update(5.0);                     // half of the 2-beat fade
    m = base;
    f.apply(node, m);
    REQUIRE(m["amount"].v[0] == Approx(6.0f));
    REQUIRE(m["mode"].v[0] == 5.0f); // snapped at the midpoint
    f.update(7.0);
    m = base;
    f.apply(node, m);
    REQUIRE(m["amount"].v[0] == Approx(10.0f));
    f.release(c.id);
    f.update(8.0);
    REQUIRE(f.level(c.id) == Approx(0.5f));
    f.update(9.0);
    REQUIRE(f.empty()); // faded out: gone
    m = base;
    f.apply(node, m);
    REQUIRE(m["amount"].v[0] == 2.0f);

    // Cut (fade 0): full while held, gone on the next update after release.
    const doc::Cue cut = make_cue(node, -4.0f, 0.0);
    f.press(cut, 10.0);
    f.update(10.0);
    m = base;
    f.apply(node, m);
    REQUIRE(m["amount"].v[0] == -4.0f);
    f.release(cut.id);
    f.update(10.01);
    REQUIRE(f.empty());
}

TEST_CASE("Sections launch on their grid, move on after their bars and follow Next / Prev", "[keys][sections]") {
    doc::Document d;
    doc::Node n;
    n.id = doc::ObjectId::generate();
    n.type = "t";
    n.params["amount"] = doc::Value::number(0.0f);
    n.params["mode"] = doc::Value::number(0.0f);
    d.nodes.push_back(n);
    const char* names[] = {"Intro", "Build", "Drop"};
    for (int i = 0; i < 3; ++i) {
        doc::Cue c = make_cue(n.id, static_cast<float>(i + 1), 2.0);
        d.cues.push_back(c);
        doc::Section s;
        s.id = doc::ObjectId::generate();
        s.name = names[i];
        s.cue = c.id;
        s.launch = 4.0;
        s.bars = i == 1 ? 2 : 0;
        s.fade = i == 1 ? 8.0 : -1.0;
        d.sections.list.push_back(s);
    }
    control::CuePlayer cues;
    control::SectionPlayer p;
    const auto frame = [&](double beats) {
        (void)cues.update(d, beats, beats);
        p.update(d, beats, cues);
    };
    REQUIRE(p.next(d, 1.0, cues)); // nothing playing: the first section, on the next bar
    REQUIRE(p.pending(d) == 0);
    frame(2.0);
    REQUIRE(p.current(d) == -1); // still waiting for beat 4
    frame(4.0);
    REQUIRE(p.current(d) == 0);
    REQUIRE(p.started() == 4.0);

    REQUIRE(p.next(d, 9.5, cues)); // Build at beat 12 with its own 8-beat fade
    frame(10.0);
    REQUIRE(p.current(d) == 0);
    frame(12.0);
    REQUIRE(p.current(d) == 1);
    REQUIRE(cues.cue() == d.cues[1].id);
    frame(16.0);
    REQUIRE(cues.progress(16.0) == Approx(0.5)); // section fade, not the cue's 2 beats
    frame(19.9);
    REQUIRE(p.current(d) == 1);
    frame(20.03); // two bars after beat 12: the drop starts exactly at beat 20
    REQUIRE(p.pending(d) == 2);
    REQUIRE(cues.start_beat() == 20.0);
    frame(20.05);
    REQUIRE(p.current(d) == 2);
    REQUIRE(p.started() == 20.0);

    REQUIRE_FALSE(p.next(d, 30.0, cues)); // last section, no loop
    d.sections.loop = true;
    REQUIRE(p.next(d, 30.0, cues));
    REQUIRE(p.pending(d) == 0);
    REQUIRE(p.prev(d, 30.0, cues)); // from the pending first section: stays at the first
    REQUIRE(p.pending(d) == 0);

    // A cue launched by hand before the section begins cancels it.
    cues.launch(d.cues[2], 30.5);
    frame(31.0);
    REQUIRE(p.pending(d) == -1);
    REQUIRE(p.current(d) == 2);

    // A section whose cue is gone cannot start.
    d.sections.list[0].cue = doc::ObjectId::generate();
    REQUIRE_FALSE(p.go(d, 0, 40.0, cues));
    REQUIRE_FALSE(p.go(d, 7, 40.0, cues));
}

TEST_CASE("Cue triggers report releases for momentary cues", "[keys][cues]") {
    doc::Document d;
    doc::Cue c;
    c.id = doc::ObjectId::generate();
    c.midi_note = 60;
    c.momentary = true;
    d.cues.push_back(c);
    auto midi = std::make_unique<control::MidiState>();
    control::CueTriggers t;
    std::vector<doc::ObjectId> fired, released;
    t.poll(d, midi.get(), nullptr, fired, &released); // first sight: adopt
    midi->on_message(0x00403C90);                     // note on
    t.poll(d, midi.get(), nullptr, fired, &released);
    REQUIRE(fired.size() == 1);
    REQUIRE(released.empty());
    midi->on_message(0x00003C80); // note off
    t.poll(d, midi.get(), nullptr, fired, &released);
    REQUIRE(released.size() == 1);
    REQUIRE(released[0] == c.id);
}

TEST_CASE("Pointer modulators give x, y, pressed and speed, and keep the last position while away", "[modulation][pointer]") {
    doc::Document d;
    std::array<doc::Modulator, 4> mods;
    for (int k = 0; k < 4; ++k) {
        mods[static_cast<std::size_t>(k)].id = doc::ObjectId::generate();
        mods[static_cast<std::size_t>(k)].type = "pointer";
        mods[static_cast<std::size_t>(k)].params["output"] = doc::Value::number(static_cast<float>(k));
    }
    d.modulators = {mods[0], mods[1], mods[2], mods[3]};
    control::Modulation m;
    control::PointerState ps;
    double t = 0.0;
    const auto step = [&](double dt, float x, float y, bool inside, bool down) {
        ps.x = x;
        ps.y = y;
        ps.inside = inside;
        ps.down = down;
        t += dt;
        m.evaluate(d, {t, t}, {nullptr, nullptr, nullptr, nullptr, &ps});
    };
    step(0.0, 0.5f, 0.5f, false, false);
    REQUIRE(m.value(mods[0].id) == 0.5f); // centre until the pointer has been seen
    step(0.1, 0.2f, 0.7f, true, false);
    REQUIRE(m.value(mods[0].id) == Approx(0.2f));
    REQUIRE(m.value(mods[1].id) == Approx(0.7f));
    REQUIRE(m.value(mods[2].id) == 0.0f);
    step(0.1, 0.3f, 0.7f, true, true);
    REQUIRE(m.value(mods[2].id) == 1.0f);
    REQUIRE(m.value(mods[3].id) > 0.0f); // moving
    // away from the picture: position holds, pressed drops
    step(0.1, 0.9f, 0.1f, false, true);
    REQUIRE(m.value(mods[0].id) == Approx(0.3f));
    REQUIRE(m.value(mods[1].id) == Approx(0.7f));
    REQUIRE(m.value(mods[2].id) == 0.0f);
    // standing still: the speed settles back to 0
    for (int k = 0; k < 60; ++k) step(0.05, 0.3f, 0.7f, true, false);
    REQUIRE(m.value(mods[3].id) == Approx(0.0f).margin(0.01f));
    // no pointer source (offline render): x / y rest where they were last seen, pressed is 0
    m.evaluate(d, {t + 0.1, 0.0}, {});
    REQUIRE(m.value(mods[2].id) == 0.0f);
}
