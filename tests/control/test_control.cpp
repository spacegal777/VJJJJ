#include "vjjjj/control/audio.hpp"
#include "vjjjj/control/midi.hpp"
#include "vjjjj/control/modulation.hpp"
#include "vjjjj/control/osc.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>
#include <vector>

using namespace vjjjj;
using namespace vjjjj::control;
using Catch::Approx;

namespace {
void put_str(std::vector<std::uint8_t>& b, const char* s) {
    for (const char* p = s; *p; ++p) b.push_back(static_cast<std::uint8_t>(*p));
    b.push_back(0);
    while (b.size() % 4) b.push_back(0);
}
void put_u32(std::vector<std::uint8_t>& b, std::uint32_t v) {
    for (int i = 3; i >= 0; --i) b.push_back(static_cast<std::uint8_t>(v >> (i * 8)));
}
std::vector<std::uint8_t> message(const char* addr, float f, std::int32_t i) {
    std::vector<std::uint8_t> b;
    put_str(b, addr);
    put_str(b, ",fiT");
    put_u32(b, std::bit_cast<std::uint32_t>(f));
    put_u32(b, static_cast<std::uint32_t>(i));
    return b;
}
} // namespace

TEST_CASE("OSC messages and bundles parse", "[control][osc]") {
    std::vector<std::tuple<std::string, int, float>> got;
    auto cb = [&](std::string_view a, int arg, float v) { got.emplace_back(std::string(a), arg, v); };
    const auto m = message("/layer/1/opacity", 0.25f, 7);
    REQUIRE(parse_osc(m.data(), m.size(), cb));
    REQUIRE(got.size() == 3);
    REQUIRE(std::get<0>(got[0]) == "/layer/1/opacity");
    REQUIRE(std::get<2>(got[0]) == 0.25f);
    REQUIRE(std::get<2>(got[1]) == 7.0f);
    REQUIRE(std::get<2>(got[2]) == 1.0f);

    got.clear();
    std::vector<std::uint8_t> bundle;
    put_str(bundle, "#bundle");
    put_u32(bundle, 0);
    put_u32(bundle, 1);
    const auto m2 = message("/b", 0.5f, 1);
    put_u32(bundle, static_cast<std::uint32_t>(m.size()));
    bundle.insert(bundle.end(), m.begin(), m.end());
    put_u32(bundle, static_cast<std::uint32_t>(m2.size()));
    bundle.insert(bundle.end(), m2.begin(), m2.end());
    REQUIRE(parse_osc(bundle.data(), bundle.size(), cb));
    REQUIRE(got.size() == 6);
    REQUIRE(std::get<0>(got[3]) == "/b");
}

TEST_CASE("Malformed OSC is rejected without reading out of bounds", "[control][osc]") {
    auto m = message("/x", 1.0f, 2);
    auto cb = [](std::string_view, int, float) {};
    REQUIRE_FALSE(parse_osc(m.data(), m.size() - 4, cb)); // truncated argument
    std::vector<std::uint8_t> bad = {'n', 'o', 0, 0};
    REQUIRE_FALSE(parse_osc(bad.data(), bad.size(), cb)); // no leading slash
    REQUIRE_FALSE(parse_osc(m.data(), 3, cb));            // not a multiple of 4
}

TEST_CASE("OscState stores the latest value per address", "[control][osc]") {
    auto s = std::make_unique<OscState>();
    s->set("/a", 0.1f);
    s->set("/b", 0.2f);
    s->set("/a", 0.3f);
    REQUIRE(s->get("/a") == 0.3f);
    REQUIRE(s->get("/b") == 0.2f);
    REQUIRE(s->get("/missing") == 0.0f);
}

TEST_CASE("MIDI CC and notes update the state", "[control][midi]") {
    auto s = std::make_unique<MidiState>();
    s->on_message(0xB0 | 2 | (21u << 8) | (127u << 16)); // CC21 = 127 on channel 3
    REQUIRE(s->get_cc(3, 21) == 1.0f);
    REQUIRE(s->get_cc(0, 21) == 1.0f); // any channel
    REQUIRE(s->get_cc(1, 21) == 0.0f);
    s->on_message(0x90 | (60u << 8) | (64u << 16));
    REQUIRE(s->get_note(1, 60) == Approx(64.0f / 127.0f));
    s->on_message(0x80 | (60u << 8));
    REQUIRE(s->get_note(1, 60) == 0.0f);
    REQUIRE(s->event_count.load() == 2);
}

TEST_CASE("LFO shapes", "[control][modulation]") {
    REQUIRE(lfo_value(0, 0.0, 1) == Approx(0.0f).margin(1e-6));
    REQUIRE(lfo_value(0, 0.5, 1) == Approx(1.0f));
    REQUIRE(lfo_value(1, 0.25, 1) == Approx(0.5f));
    REQUIRE(lfo_value(2, 1.75, 1) == Approx(0.75f));
    REQUIRE(lfo_value(3, 0.2, 1) == 1.0f);
    REQUIRE(lfo_value(4, 3.2, 9) == lfo_value(4, 3.9, 9)); // sample & hold is constant within a cycle
}

TEST_CASE("Mappings apply in replace, add and multiply modes", "[control][modulation]") {
    doc::Document d;
    doc::Modulator m{doc::ObjectId::generate(), "midi_cc", "cc", {{"channel", doc::Value::number(1)}, {"number", doc::Value::number(7)}}};
    d.modulators.push_back(m);
    const doc::ObjectId node = doc::ObjectId::generate();
    d.mappings.push_back({doc::ObjectId::generate(), m.id, node, "a", 0, 10, 20, doc::MapMode::Replace});
    d.mappings.push_back({doc::ObjectId::generate(), m.id, node, "b", 1, 0, 2, doc::MapMode::Add});
    d.mappings.push_back({doc::ObjectId::generate(), m.id, node, "c", 0, 0, 4, doc::MapMode::Multiply});
    auto midi = std::make_unique<MidiState>();
    midi->on_message(0xB0 | (7u << 8) | (127u << 16)); // full

    Modulation mod;
    mod.evaluate(d, {0, 0}, {midi.get(), nullptr, nullptr});
    REQUIRE(mod.value(m.id) == 1.0f);
    doc::ParamMap p{{"a", doc::Value::number(0)}, {"b", doc::Value::number(0, 1)}, {"c", doc::Value::number(0.5f)}};
    mod.apply(d, node, p);
    REQUIRE(p["a"].v[0] == 20.0f);
    REQUIRE(p["b"].v[1] == 3.0f);
    REQUIRE(p["c"].v[0] == 2.0f);
}

TEST_CASE("FFT finds a sine's frequency bin", "[control][audio]") {
    std::vector<std::complex<float>> x(1024);
    for (std::size_t i = 0; i < x.size(); ++i) x[i] = {std::sin(2.0f * std::numbers::pi_v<float> * 32.0f * i / 1024.0f), 0.0f};
    fft(x);
    std::size_t peak = 1;
    for (std::size_t i = 1; i < 512; ++i)
        if (std::abs(x[i]) > std::abs(x[peak])) peak = i;
    REQUIRE(peak == 32);
}

TEST_CASE("Audio analysis separates bands and detects onsets", "[control][audio]") {
    AudioAnalysis a(48000.0f);
    std::vector<float> silence(4800, 0.0f), kick(4800);
    for (std::size_t i = 0; i < kick.size(); ++i) kick[i] = 0.8f * std::sin(2.0f * std::numbers::pi_v<float> * 60.0f * i / 48000.0f);
    a.push(silence);
    REQUIRE(a.features().low < 0.05f);
    const auto beats_before = a.features().beats;
    a.push(kick);
    REQUIRE(a.features().low > a.features().high);
    REQUIRE(a.features().beats > beats_before);
}

TEST_CASE("Mapping curves and steps shape the modulator value", "[control][modulation]") {
    for (int c = 0; c < 4; ++c) {
        REQUIRE(map_curve(c, 0.0f) == Catch::Approx(0.0f).margin(1e-6));
        REQUIRE(map_curve(c, 1.0f) == Catch::Approx(1.0f));
        float prev = -1.0f; // monotonic
        for (int i = 0; i <= 20; ++i) {
            const float y = map_curve(c, i / 20.0f);
            REQUIRE(y >= prev);
            prev = y;
        }
    }
    REQUIRE(map_curve(1, 0.5f) < 0.5f); // exponential starts slow
    REQUIRE(map_curve(2, 0.5f) > 0.5f); // logarithmic starts fast
    REQUIRE(map_curve(3, 0.5f) == Catch::Approx(0.5f));
    REQUIRE(map_quantise(0, 0.37f) == 0.37f);
    REQUIRE(map_quantise(5, 0.37f) == Catch::Approx(0.25f)); // levels 0, .25, .5, .75, 1
    REQUIRE(map_quantise(2, 0.6f) == 1.0f);
}

TEST_CASE("Mapping smoothing follows engine time and macros drive mappings", "[control][modulation]") {
    doc::Document d;
    doc::Modulator m{doc::ObjectId::generate(), "macro", "Macro 1", {{"value", doc::Value::number(0)}}};
    d.modulators.push_back(m);
    const doc::ObjectId node = doc::ObjectId::generate();
    doc::Mapping map{doc::ObjectId::generate(), m.id, node, "a", 0, 0, 1, doc::MapMode::Replace};
    map.smooth = 0.1f;
    d.mappings.push_back(map);
    Modulation mod;
    mod.evaluate(d, {0.0, 0}, {});
    REQUIRE(mod.mapping_value(map.id) == 0.0f);
    d.modulators[0].params["value"] = doc::Value::number(1);
    mod.evaluate(d, {0.1, 0}, {}); // one time constant later: 1 - e^-1
    REQUIRE(mod.value(m.id) == 1.0f);
    REQUIRE(mod.mapping_value(map.id) == Catch::Approx(1.0 - std::exp(-1.0)).margin(1e-4));
    for (int i = 2; i <= 20; ++i) mod.evaluate(d, {0.1 * i, 0}, {});
    REQUIRE(mod.mapping_value(map.id) > 0.999f);
    doc::ParamMap p{{"a", doc::Value::number(0)}};
    mod.apply(d, node, p);
    REQUIRE(p["a"].v[0] == Catch::Approx(mod.mapping_value(map.id)));
    // A seek (time going backwards) snaps instead of gliding.
    d.modulators[0].params["value"] = doc::Value::number(0);
    mod.evaluate(d, {0.0, 0}, {});
    REQUIRE(mod.mapping_value(map.id) == 0.0f);
}

TEST_CASE("Audio analysis exposes 8 log bands", "[control][audio]") {
    REQUIRE(audio_band_edge(0) == Catch::Approx(30.0f));
    REQUIRE(audio_band_edge(8) == Catch::Approx(16000.0f));
    AudioAnalysis a(48000.0f);
    std::vector<float> tone(9600);
    for (std::size_t i = 0; i < tone.size(); ++i) tone[i] = 0.5f * std::sin(2.0f * std::numbers::pi_v<float> * 4000.0f * i / 48000.0f);
    a.push(tone);
    // 4 kHz lies in band 7 (3.3-7.3 kHz, index 6).
    const auto& b = a.features().bands;
    std::size_t peak = 0;
    for (std::size_t k = 1; k < b.size(); ++k)
        if (b[k] > b[peak]) peak = k;
    REQUIRE(peak == 6);
    REQUIRE(b[6] > 0.0f);
    REQUIRE(b[0] < b[6]);
}
