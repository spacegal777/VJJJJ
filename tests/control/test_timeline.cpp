#include "vjjjj/control/modulation.hpp"
#include "vjjjj/control/timeline.hpp"
#include "vjjjj/doc/commands.hpp"
#include "vjjjj/doc/history.hpp"
#include "vjjjj/doc/serialize.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using namespace vjjjj;
using Catch::Approx;

namespace {
doc::Track track(std::vector<doc::Key> keys) {
    doc::Track t;
    t.id = doc::ObjectId::generate();
    t.node = doc::ObjectId::generate();
    t.param = "p";
    t.keys = std::move(keys);
    return t;
}
} // namespace

TEST_CASE("Track interpolation: linear, smooth, step, clamping", "[timeline]") {
    auto lin = track({{0, 0, doc::Interp::Linear}, {4, 8, doc::Interp::Linear}});
    REQUIRE(control::evaluate_track(lin, -1) == 0.0f);
    REQUIRE(control::evaluate_track(lin, 1) == Approx(2.0f));
    REQUIRE(control::evaluate_track(lin, 9) == 8.0f);
    auto smooth = track({{0, 0, doc::Interp::Smooth}, {2, 1, doc::Interp::Smooth}});
    REQUIRE(control::evaluate_track(smooth, 1) == Approx(0.5f));
    REQUIRE(control::evaluate_track(smooth, 0.5) < 0.25f); // eases in
    auto step = track({{0, 3, doc::Interp::Step}, {1, 7, doc::Interp::Step}});
    REQUIRE(control::evaluate_track(step, 0.99) == 3.0f);
    REQUIRE(control::evaluate_track(step, 1.0) == 7.0f);
    REQUIRE(control::evaluate_track(track({}), 1.0) == 0.0f);
}

TEST_CASE("Playing timeline overrides base values and mappings; recording punches in", "[timeline]") {
    doc::Document d;
    doc::Track t = track({{0, 5, doc::Interp::Linear}, {2, 5, doc::Interp::Linear}});
    d.timeline.tracks.push_back(t);
    doc::Modulator m{doc::ObjectId::generate(), "lfo", "l", {}};
    d.modulators.push_back(m);
    d.mappings.push_back({doc::ObjectId::generate(), m.id, t.node, "p", 0, 100, 100, doc::MapMode::Replace});
    control::Modulation mod;
    mod.evaluate(d, {0, 0}, {});

    doc::ParamMap params{{"p", doc::Value::number(1)}};
    control::TimelinePlayback pb{&d.timeline, 1.0, nullptr};
    control::apply_timeline(pb, t.node, params);
    mod.apply(d, t.node, params, &pb);
    REQUIRE(params["p"].v[0] == 5.0f); // track wins over the mapping

    // While recording this target, the track is not played back and the mapping applies.
    std::vector<doc::ParamTarget> rec{{t.node, "p", 0}};
    control::TimelinePlayback recording{&d.timeline, 1.0, &rec};
    params["p"] = doc::Value::number(1);
    control::apply_timeline(recording, t.node, params);
    mod.apply(d, t.node, params, &recording);
    REQUIRE(params["p"].v[0] == 100.0f);

    // Stopped timeline: no effect.
    params["p"] = doc::Value::number(1);
    control::apply_timeline({}, t.node, params);
    REQUIRE(params["p"].v[0] == 1.0f);
}

TEST_CASE("Timeline commands, automation writes and serialization", "[timeline][doc]") {
    doc::History h;
    doc::DocPtr d = std::make_shared<doc::Document>();
    const doc::ObjectId n = doc::ObjectId::generate();
    auto apply = [&](doc::CommandPtr c) {
        auto next = h.apply(d, *c);
        if (next) d = next;
        return next != nullptr;
    };
    REQUIRE(apply(doc::add_node(n, "vjjjj.fx.blur", 0, 0)));
    // Recording creates the track and keeps keys sorted; overwrite removes keys in between.
    REQUIRE(apply(doc::write_keys({{n, "radius", 0, 1.0, 2.0f}, {n, "radius", 0, 3.0, 4.0f}}, 99)));
    REQUIRE(apply(doc::write_keys({{n, "radius", 0, 2.0, 9.0f}}, 99)));
    REQUIRE(d->timeline.tracks.size() == 1);
    REQUIRE(d->timeline.tracks[0].keys.size() == 3);
    REQUIRE(d->timeline.tracks[0].keys[1].v == 9.0f);
    REQUIRE(apply(doc::write_keys({{n, "radius", 0, 3.5, 1.0f, 0.5}}, 99))); // overwrite (0.5, 3.5)
    REQUIRE(d->timeline.tracks[0].keys.size() == 1);
    // The whole recording pass is one undo step.
    d = h.undo(d);
    REQUIRE(d->timeline.tracks.empty());
    d = h.redo(d);

    const doc::ObjectId tid = d->timeline.tracks[0].id;
    REQUIRE(apply(doc::set_key(tid, {0.0, 0.5f, doc::Interp::Step})));
    REQUIRE(apply(doc::move_key(tid, 0.0, {0.25, 0.75f, doc::Interp::Step})));
    REQUIRE(d->timeline.tracks[0].keys.front().t == 0.25);
    REQUIRE(apply(doc::set_timeline(32, false)));

    auto back = doc::from_json(doc::to_json(*d));
    REQUIRE(back.has_value());
    REQUIRE(back->timeline.length == 32.0);
    REQUIRE_FALSE(back->timeline.loop);
    REQUIRE(back->timeline.tracks.size() == 1);
    REQUIRE(back->timeline.tracks[0].keys.size() == 2);
    REQUIRE(back->timeline.tracks[0].keys[0].interp == doc::Interp::Step);
    REQUIRE(doc::to_json(*back) == doc::to_json(*d));

    // Removing the node removes its tracks.
    REQUIRE(apply(doc::remove_node(n)));
    REQUIRE(d->timeline.tracks.empty());
}
