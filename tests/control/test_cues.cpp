#include "vjjjj/control/cues.hpp"
#include "vjjjj/control/midi.hpp"
#include "vjjjj/control/osc.hpp"
#include "vjjjj/doc/commands.hpp"
#include "vjjjj/doc/history.hpp"
#include "vjjjj/doc/serialize.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using namespace vjjjj;
using Catch::Approx;

namespace {
struct Fixture {
    doc::Document d;
    doc::ObjectId node = doc::ObjectId::generate();
    doc::Cue cue;
    Fixture() {
        doc::Node n;
        n.id = node;
        n.type = "t";
        n.params["amount"] = doc::Value::number(0.0f);
        n.params["mode"] = doc::Value::number(0.0f);
        d.nodes.push_back(n);
        cue.id = doc::ObjectId::generate();
        cue.name = "A";
        cue.fade = 4.0;
        cue.quantize = 4.0;
        cue.values.push_back({node, "amount", doc::Value::number(8.0f), false});
        cue.values.push_back({node, "mode", doc::Value::number(3.0f), true});
        d.cues.push_back(cue);
    }
    doc::ParamMap base() const { return d.nodes[0].params; }
};
} // namespace

TEST_CASE("Cue launch waits for the quantise boundary, then fades", "[cues]") {
    Fixture f;
    control::CuePlayer p;
    p.launch(f.cue, 1.5); // next bar (4 beats) starts at beat 4
    REQUIRE(p.start_beat() == 4.0);
    REQUIRE_FALSE(p.update(f.d, 3.9, 0.0));
    doc::ParamMap m = f.base();
    p.apply(f.node, m);
    REQUIRE(m["amount"].v[0] == 0.0f); // still waiting: untouched

    REQUIRE_FALSE(p.update(f.d, 6.0, 1.0)); // halfway through a 4-beat fade (smoothstep(0.5) = 0.5)
    m = f.base();
    p.apply(f.node, m);
    REQUIRE(m["amount"].v[0] == Approx(4.0f));
    REQUIRE(m["mode"].v[0] == 3.0f); // snapped at the midpoint

    REQUIRE_FALSE(p.update(f.d, 5.0, 1.1)); // a quarter in: snapped values not switched yet
    m = f.base();
    p.apply(f.node, m);
    REQUIRE(m["mode"].v[0] == 0.0f);
    REQUIRE(m["amount"].v[0] < 4.0f);
}

TEST_CASE("Cue fade completion commits once and holds until the document has the values", "[cues]") {
    Fixture f;
    control::CuePlayer p;
    p.launch(f.cue, 0.0); // exactly on a boundary: starts now
    REQUIRE(p.start_beat() == 0.0);
    doc::ParamMap m = f.base();
    REQUIRE_FALSE(p.update(f.d, 0.0, 0.0));
    p.apply(f.node, m);
    REQUIRE(p.update(f.d, 4.0, 1.0)); // completed: owner commits
    REQUIRE(p.phase() == control::CuePlayer::Phase::Holding);
    REQUIRE_FALSE(p.update(f.d, 4.1, 1.05)); // reported only once
    m = f.base();
    p.apply(f.node, m);
    REQUIRE(m["amount"].v[0] == 8.0f); // held while the snapshot is not there yet

    doc::History h;
    auto cur = std::make_shared<const doc::Document>(f.d);
    auto next = h.apply(cur, *doc::recall_cue(f.cue.id));
    REQUIRE(next);
    REQUIRE(next->find_node(f.node)->params.at("amount").v[0] == 8.0f);
    p.update(*next, 4.2, 1.1);
    REQUIRE(p.phase() == control::CuePlayer::Phase::Idle);
}

TEST_CASE("Cue hold gives up after a timeout if the commit never arrives", "[cues]") {
    Fixture f;
    control::CuePlayer p;
    f.cue.fade = 0.0;
    f.cue.quantize = 0.0;
    p.launch(f.cue, 2.3);
    REQUIRE(p.update(f.d, 2.3, 10.0)); // cut: completes immediately
    p.update(f.d, 2.4, 10.0 + control::CuePlayer::kHoldTimeout + 0.1);
    REQUIRE(p.phase() == control::CuePlayer::Phase::Idle);
}

TEST_CASE("Relaunching during a fade continues from the current value", "[cues]") {
    Fixture f;
    control::CuePlayer p;
    f.cue.quantize = 0.0;
    p.launch(f.cue, 0.0);
    p.update(f.d, 2.0, 0.0); // amount at 4
    doc::ParamMap m = f.base();
    p.apply(f.node, m);
    REQUIRE(m["amount"].v[0] == Approx(4.0f));

    doc::Cue back = f.cue;
    back.id = doc::ObjectId::generate();
    back.values = {{f.node, "amount", doc::Value::number(0.0f), false}};
    p.launch(back, 2.0);
    p.update(f.d, 2.0, 0.1); // fade start: still at 4, not jumping to the base value 0
    m = f.base();
    p.apply(f.node, m);
    REQUIRE(m["amount"].v[0] == Approx(4.0f));
}

TEST_CASE("Cue triggers fire on MIDI note and OSC rising edges only", "[cues]") {
    Fixture f;
    f.d.cues[0].midi_note = 60;
    f.d.cues[0].osc_address = "/cue/a";
    control::MidiState midi;
    control::OscState osc;
    control::CueTriggers t;
    std::vector<doc::ObjectId> fired;
    t.poll(f.d, &midi, &osc, fired); // first sight: adopt state
    REQUIRE(fired.empty());
    midi.on_message(0x00403C90); // note on, ch1, note 60, vel 64
    t.poll(f.d, &midi, &osc, fired);
    REQUIRE(fired.size() == 1);
    t.poll(f.d, &midi, &osc, fired); // still held: no repeat
    REQUIRE(fired.size() == 1);
    midi.on_message(0x00003C80); // note off
    t.poll(f.d, &midi, &osc, fired);
    osc.set("/cue/a", 1.0f);
    t.poll(f.d, &midi, &osc, fired);
    REQUIRE(fired.size() == 2);
}

TEST_CASE("Cue commands, undo and JSON round trip", "[cues][serialize]") {
    Fixture f;
    doc::History h;
    auto cur = std::make_shared<const doc::Document>(f.d);
    doc::Cue b;
    b.id = doc::ObjectId::generate();
    b.name = "B";
    b.midi_note = 61;
    b.midi_channel = 2;
    b.osc_address = "/cue/b";
    b.values.push_back({f.node, "label", doc::Value::string("こんにちは"), true});
    auto next = h.apply(cur, *doc::add_cue(b));
    REQUIRE(next);
    REQUIRE(next->cues.size() == 2);
    next = h.apply(next, *doc::move_cue(b.id, 0));
    REQUIRE(next->cues[0].id == b.id);
    b.fade = 1000.0; // clamped
    next = h.apply(next, *doc::update_cue(b));
    REQUIRE(next->cues[0].fade == 256.0);

    const std::string text = doc::to_json(*next);
    auto back = doc::from_json(text);
    REQUIRE(back.has_value());
    REQUIRE(back->cues.size() == 2);
    REQUIRE(back->cues[0].midi_note == 61);
    REQUIRE(back->cues[0].midi_channel == 2);
    REQUIRE(back->cues[0].osc_address == "/cue/b");
    REQUIRE(back->cues[0].values[0].value.s == "こんにちは");
    REQUIRE(back->cues[0].values[0].snap);
    REQUIRE(back->cues[1].values.size() == 2);
    REQUIRE(doc::to_json(*back) == text);

    // Removing a node drops its cue values; undo brings them back.
    auto removed = h.apply(next, *doc::remove_node(f.node));
    REQUIRE(removed->cues[1].values.empty());
    auto undone = h.undo(removed);
    REQUIRE(undone);
    REQUIRE(undone->cues[1].values.size() == 2);

    next = h.apply(next, *doc::remove_cue(b.id));
    REQUIRE(next->cues.size() == 1);
}

TEST_CASE("Unknown cue fields are preserved", "[cues][serialize]") {
    const char* text = R"({
      "format": "vjjjj.project", "schemaVersion": 1, "nodes": [], "links": [], "modulators": [], "mappings": [],
      "cues": [ { "id": "00000000000000c1", "name": "x", "values": [], "futureCueField": 5 } ]
    })";
    auto d = doc::from_json(text);
    REQUIRE(d.has_value());
    REQUIRE(d->cues.size() == 1);
    REQUIRE(doc::to_json(*d).find("futureCueField") != std::string::npos);
}

TEST_CASE("Assigning a trigger while its note is held does not launch the cue", "[cues]") {
    Fixture f;
    control::MidiState midi;
    control::CueTriggers t;
    std::vector<doc::ObjectId> fired;
    t.poll(f.d, &midi, nullptr, fired);
    midi.on_message(0x00403C90); // the note used for MIDI learn is still down
    f.d.cues[0].midi_note = 60;  // learn result arrives in the next snapshot
    t.poll(f.d, &midi, nullptr, fired);
    REQUIRE(fired.empty());
    midi.on_message(0x00003C80);
    t.poll(f.d, &midi, nullptr, fired);
    midi.on_message(0x00403C90);
    t.poll(f.d, &midi, nullptr, fired);
    REQUIRE(fired.size() == 1);
}

TEST_CASE("Media bin slot triggers fire on rising edges only", "[cues][bin]") {
    doc::Document d;
    doc::MediaBin b;
    b.id = doc::ObjectId::generate();
    b.slots.resize(2);
    b.slots[1].path = "b.mp4";
    b.slots[1].midi_note = 60;
    b.slots[1].osc_address = "/bin/b";
    d.bins.push_back(b);
    control::MidiState midi;
    control::OscState osc;
    control::BinTriggers t;
    std::vector<control::BinTriggers::Fired> fired;
    midi.on_message(0x00403C90); // held while the trigger first appears: adopted, not fired
    t.poll(d, &midi, &osc, fired);
    REQUIRE(fired.empty());
    midi.on_message(0x00003C80);
    t.poll(d, &midi, &osc, fired);
    midi.on_message(0x00403C90);
    t.poll(d, &midi, &osc, fired);
    t.poll(d, &midi, &osc, fired); // still held
    REQUIRE(fired.size() == 1);
    REQUIRE(fired[0].bin == b.id);
    REQUIRE(fired[0].slot == 1);
    midi.on_message(0x00003C80);
    t.poll(d, &midi, &osc, fired);
    osc.set("/bin/b", 1.0f);
    t.poll(d, &midi, &osc, fired);
    REQUIRE(fired.size() == 2);
}
