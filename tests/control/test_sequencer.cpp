#include "vjjjj/control/cues.hpp"
#include "vjjjj/control/midi.hpp"
#include "vjjjj/control/modulation.hpp"
#include "vjjjj/control/sequencer.hpp"
#include "vjjjj/doc/commands.hpp"
#include "vjjjj/doc/history.hpp"
#include "vjjjj/doc/serialize.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using namespace vjjjj;
using Catch::Approx;

namespace {
doc::Sequencer make_seq(int lanes = 1) {
    doc::Sequencer s;
    s.id = doc::ObjectId::generate();
    s.steps = 16;
    s.division = 4.0f; // 1/16
    s.patterns.push_back({"A", {}});
    for (int i = 0; i < lanes; ++i) {
        doc::SeqLane l;
        l.id = doc::ObjectId::generate();
        l.hold = 0.5f;
        l.release = 0.0f;
        s.lanes.push_back(l);
        s.patterns[0].cells.push_back(std::vector<doc::SeqCell>(16));
    }
    return s;
}
} // namespace

TEST_CASE("Sequencer steps follow the beat clock, division and swing", "[control][seq]") {
    doc::Sequencer s = make_seq();
    REQUIRE(control::seq_step_at(s, 0.0) == 0);
    REQUIRE(control::seq_step_at(s, 0.26) == 1);  // 1/16 steps at 4 per beat
    REQUIRE(control::seq_step_at(s, 1.0) == 4);
    s.division = 3.0f;                             // 1/8 triplets
    REQUIRE(control::seq_step_at(s, 1.0) == 3);
    s.division = 4.0f;
    s.swing = 0.5f;                                // odd steps start half a step late
    REQUIRE(control::seq_step_at(s, 0.3) == 0);    // 1.2 steps: still in step 0
    REQUIRE(control::seq_step_at(s, 0.4) == 1);    // 1.6 steps: step 1
    REQUIRE(control::seq_step_start(3, 0.5f) == Approx(3.5));
}

TEST_CASE("Sequencer gate, ratchet, probability and pool lanes", "[control][seq]") {
    doc::Sequencer s = make_seq(2);
    s.patterns[0].cells[0][0].on = true;
    s.patterns[0].cells[0][4].on = true;
    s.patterns[0].cells[0][4].ratchet = 2;
    s.patterns[0].cells[0][4].velocity = 0.5f;
    // step 0: on for half a step
    REQUIRE(control::seq_pattern_value(s, 0, 0, 0.01) == Approx(1.0f));
    REQUIRE(control::seq_pattern_value(s, 0, 0, 0.20) == Approx(0.0f)); // 0.8 steps: past the hold
    REQUIRE(control::seq_pattern_value(s, 0, 0, 0.30) == Approx(0.0f)); // step 1 is off
    // step 4 with ratchet 2: hits at 4.0 and 4.5 steps, velocity 0.5
    REQUIRE(control::seq_pattern_value(s, 0, 0, 1.0 + 0.05) == Approx(0.5f));  // 4.2 steps
    REQUIRE(control::seq_pattern_value(s, 0, 0, 1.0 + 0.14) == Approx(0.5f));  // 4.56 steps: second hit
    // stopped sequencer: nothing
    s.playing = false;
    REQUIRE(control::seq_pattern_value(s, 0, 0, 0.01) == 0.0f);
    s.playing = true;

    // probability: deterministic per (seed, lane, step) and roughly the requested share
    for (auto& c : s.patterns[0].cells[1]) {
        c.on = true;
        c.probability = 0.25f;
    }
    int fired = 0;
    for (long long n = 0; n < 4000; ++n) fired += control::seq_fires(s, 1, n) ? 1 : 0;
    REQUIRE(fired > 800);
    REQUIRE(fired < 1200);
    REQUIRE(control::seq_fires(s, 1, 77) == control::seq_fires(s, 1, 77));
    const bool before = control::seq_fires(s, 1, 77);
    s.seed = 999;
    int differs = 0;
    for (long long n = 0; n < 64; ++n) {
        s.seed = 1;
        const bool a = control::seq_fires(s, 1, n);
        s.seed = 999;
        differs += a != control::seq_fires(s, 1, n) ? 1 : 0;
    }
    (void)before;
    REQUIRE(differs > 0); // a new seed rerolls

    // pool lane: exactly one of the slots is lit per hit, all slots get used
    s.lanes[1].kind = 1;
    s.lanes[1].pool = 3;
    for (auto& c : s.patterns[0].cells[1]) c.probability = 1.0f;
    int used[3] = {0, 0, 0};
    for (int step = 0; step < 48; ++step) {
        const double beats = (step + 0.1) / 4.0;
        int lit = 0;
        for (int k = 0; k < 3; ++k)
            if (control::seq_pattern_value(s, 1, k, beats) > 0.5f) {
                ++lit;
                ++used[k];
            }
        REQUIRE(lit == 1);
    }
    REQUIRE(used[0] > 0);
    REQUIRE(used[1] > 0);
    REQUIRE(used[2] > 0);
}

TEST_CASE("Sequencer lanes drive parameters through seq modulators; JSON round trip", "[control][seq]") {
    doc::History h;
    doc::DocPtr d = std::make_shared<const doc::Document>();
    const doc::ObjectId node = doc::ObjectId::generate();
    d = h.apply(d, *doc::add_node(node, "vjjjj.fx.rgb_split", 0, 0));
    doc::Sequencer s = make_seq();
    s.patterns[0].cells[0][0].on = true;
    s.lanes[0].extra_json = R"({"future":1})";
    d = h.apply(d, *doc::add_sequencer(s));
    const doc::ObjectId mod = doc::ObjectId::generate();
    d = h.apply(d, *doc::add_modulator(mod, "seq", {{"sequencer", doc::Value::string(s.id.to_hex())}, {"lane", doc::Value::string(s.lanes[0].id.to_hex())},
                                                    {"slot", doc::Value::number(0)}}));
    d = h.apply(d, *doc::add_mapping({doc::ObjectId::generate(), mod, node, "amount", 0, 0.0f, 40.0f, doc::MapMode::Replace}));

    control::Modulation m;
    m.evaluate(*d, {0.0, 0.01}, {});
    doc::ParamMap params{{"amount", doc::Value::number(8)}};
    m.apply(*d, node, params);
    REQUIRE(params["amount"].v[0] == Approx(40.0f));
    m.evaluate(*d, {0.0, 0.30}, {});
    params["amount"] = doc::Value::number(8);
    m.apply(*d, node, params);
    REQUIRE(params["amount"].v[0] == Approx(0.0f));
    REQUIRE(m.lane_value(s.lanes[0].id) == 0.0f);

    const std::string text = doc::to_json(*d);
    auto back = doc::from_json(text);
    REQUIRE(back.has_value());
    REQUIRE(back->sequencers.size() == 1);
    REQUIRE(back->sequencers[0] == d->sequencers[0]);

    // removing the sequencer takes its modulators and mappings with it
    d = h.apply(d, *doc::remove_sequencer(s.id));
    REQUIRE(d->sequencers.empty());
    REQUIRE(d->modulators.empty());
    REQUIRE(d->mappings.empty());
}

TEST_CASE("Sequencer from a saved project drives its mapping at any beat", "[control][seq]") {
    auto d = doc::from_json(R"JSON({"format": "vjjjj.project", "schemaVersion": 1, "sequencers": [{"id": "00000000000000a1", "name": "G", "steps": 16, "division": 4, "swing": 0, "seed": 1, "playing": true, "active": 0, "lanes": [{"id": "00000000000000b1", "name": "L1", "kind": "gate", "envelope": [0, 0.6, 0.3], "pool": 1}], "patterns": [{"name": "A", "cells": [[1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0]]}]}], "modulators": [{"id": "00000000000000c1", "type": "seq", "label": "L1", "params": {"sequencer": "00000000000000a1", "lane": "00000000000000b1", "slot": [0, 0, 0, 0]}}], "mappings": [{"id": "00000000000000d1", "source": "00000000000000c1", "node": "0000000000000004", "param": "amount", "component": 0, "range": [0, 60], "mode": 0}], "nodes": [{"id": "0000000000000004", "type": "vjjjj.fx.rgb_split", "pos": [0, 0], "params": {"amount": [0, 0, 0, 0]}}], "links": []})JSON");
    REQUIRE(d.has_value());
    REQUIRE(d->sequencers.size() == 1);
    REQUIRE(d->modulators.size() == 1);
    control::Modulation m;
    int on = 0;
    for (int k = 0; k < 64; ++k) {
        const double beats = 25.0 + k * 0.0625 + 0.01;
        m.evaluate(*d, {beats * 0.5, beats}, {});
        on += m.value(d->modulators[0].id) > 0.5f ? 1 : 0;
    }
    REQUIRE(on > 16);
}

TEST_CASE("A MIDI note switches the sequencer pattern once per press", "[control][sequencer]") {
    doc::Document d;
    doc::Sequencer q;
    q.id = doc::ObjectId::generate();
    q.patterns.resize(3);
    q.patterns[2].midi_note = 40;
    q.patterns[2].midi_channel = 0;
    d.sequencers.push_back(q);
    control::MidiState midi;
    control::PatternTriggers trig;
    std::vector<control::PatternTriggers::Fired> fired;
    trig.poll(d, &midi, fired); // adopt
    CHECK(fired.empty());
    midi.on_message(0x92u | (40u << 8) | (100u << 16)); // note on, channel 3
    trig.poll(d, &midi, fired);
    REQUIRE(fired.size() == 1);
    CHECK(fired[0].pattern == 2);
    CHECK(fired[0].sequencer == q.id);
    fired.clear();
    trig.poll(d, &midi, fired); // still held: no repeat
    CHECK(fired.empty());
}

TEST_CASE("Pattern MIDI notes survive a JSON round trip", "[control][sequencer]") {
    doc::Document d;
    doc::Sequencer q;
    q.id = doc::ObjectId::generate();
    q.patterns.resize(2);
    q.patterns[1].midi_note = 61;
    q.patterns[1].midi_channel = 10;
    d.sequencers.push_back(q);
    auto back = doc::from_json(doc::to_json(d));
    REQUIRE(back);
    REQUIRE(back->sequencers.size() == 1);
    CHECK(back->sequencers[0].patterns[1].midi_note == 61);
    CHECK(back->sequencers[0].patterns[1].midi_channel == 10);
    CHECK(back->sequencers[0].patterns[0].midi_note == -1);
}
