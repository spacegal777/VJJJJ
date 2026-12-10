// Text rasterizer (DirectWrite on its own thread) into caller-owned slots.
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

#include "vjjjj/media/thumbnails.hpp"

#include <filesystem>
#include <fstream>

TEST_CASE("Thumbnails are decoded, scaled and cropped from an image clip", "[media][thumbnails]") {
    // 64x32 BMP: left half green, right half red (crop to 16:9 keeps both halves)
    const auto path = std::filesystem::temp_directory_path() / "vjjjj_thumb_test.bmp";
    const int w = 64, h = 32, row = w * 3;
    std::vector<std::uint8_t> f(54 + static_cast<std::size_t>(row * h), 0);
    auto put32 = [&](std::size_t at, std::uint32_t v) { std::memcpy(&f[at], &v, 4); };
    f[0] = 'B';
    f[1] = 'M';
    put32(2, static_cast<std::uint32_t>(f.size()));
    put32(10, 54);
    put32(14, 40);
    put32(18, w);
    put32(22, h);
    f[26] = 1;
    f[28] = 24;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            std::uint8_t* p = &f[54 + static_cast<std::size_t>(y * row + x * 3)];
            p[1] = x < w / 2 ? 255 : 0; // G
            p[2] = x < w / 2 ? 0 : 255; // R
        }
    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(f.data()), static_cast<std::streamsize>(f.size()));
    const std::u8string u = path.u8string();
    const auto r = vjjjj::media::ThumbnailCache::make(std::string(u.begin(), u.end()));
    REQUIRE(r.ok);
    REQUIRE(r.rgba.size() == static_cast<std::size_t>(vjjjj::media::ThumbnailCache::kWidth * vjjjj::media::ThumbnailCache::kHeight * 4));
    const std::size_t mid_row = static_cast<std::size_t>(vjjjj::media::ThumbnailCache::kHeight / 2) * vjjjj::media::ThumbnailCache::kWidth * 4;
    REQUIRE(r.rgba[mid_row + 10 * 4 + 1] > 200); // left: green
    REQUIRE(r.rgba[mid_row + (vjjjj::media::ThumbnailCache::kWidth - 10) * 4 + 0] > 200); // right: red
    REQUIRE_FALSE(vjjjj::media::ThumbnailCache::make("Z:/no/such/file.mp4").ok);
}
