// Text rasterizer (DirectWrite / CoreText on its own thread) into caller-owned slots.
#include "vjjjj/media/text_rasterizer.hpp"

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

using namespace vjjjj::media;

TEST_CASE("Text is rasterised off-thread into a slot, newest request wins", "[media][text]") {
    constexpr std::uint32_t w = 256, h = 128;
    std::vector<std::uint8_t> a(w * 4 * h), b(w * 4 * h);
    std::array<TextRasterizer::Slot, TextRasterizer::kSlots> slots{{{a.data(), w * 4}, {b.data(), w * 4}}};
    std::atomic<std::uint64_t> completed{100};
    TextRasterizer r(w, h, slots, [&] { return completed.load(); });

    TextStyle s;
    s.text = "VJ ライブ";
    s.size = 60;
    REQUIRE(r.request(s));

    std::optional<int> got;
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!got && std::chrono::steady_clock::now() < end) {
        got = r.take();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    REQUIRE(got.has_value());
    REQUIRE(r.error().empty());
    const std::vector<std::uint8_t>& img = *got == 0 ? a : b;
    std::uint64_t coverage = 0;
    for (std::size_t i = 3; i < img.size(); i += 4) coverage += img[i];
    REQUIRE(coverage > 1000);           // glyphs were drawn
    REQUIRE(img[3] == 0);               // top-left corner stays transparent (centered text)
    REQUIRE_FALSE(r.take().has_value()); // nothing newer

    // The slot goes back to the rasterizer once the GPU fence passes.
    r.release_after(*got, 101);
    s.text = "2";
    REQUIRE(r.request(s));
    completed = 101;
    got.reset();
    while (!got && std::chrono::steady_clock::now() < end + std::chrono::seconds(5)) {
        got = r.take();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    REQUIRE(got.has_value());
    r.request_stop();
}
