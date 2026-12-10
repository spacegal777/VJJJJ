// Collect Media end to end: the worker copies into "<project>_media" and reports what to relink.
#include "vjjjj/app/media_collector.hpp"

#include <catch2/catch_test_macros.hpp>


#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>

using namespace vjjjj;
namespace fs = std::filesystem;

namespace {
std::string u8(const fs::path& p) {
    const std::u8string s = p.generic_u8string();
    return std::string(s.begin(), s.end());
}
std::optional<app::MediaCollector::Result> wait_result(app::MediaCollector& c) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (std::chrono::steady_clock::now() < end) {
        if (auto r = c.take_result()) return r;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return std::nullopt;
}
} // namespace

TEST_CASE("Media collector copies files next to the project on its own thread", "[app][collect]") {
    const fs::path root = fs::temp_directory_path() / ("vjjjj_collector_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root / "src");
    fs::create_directories(root / "set");
    {
        std::ofstream(root / "src" / "a.mp4", std::ios::binary) << std::string(3'000'000, 'a');
        std::ofstream(root / "src" / "b.png", std::ios::binary) << "png";
    }
    const std::string project = u8(root / "set" / "live.vjjjj");

    app::MediaCollector c;
    REQUIRE(c.start({u8(root / "src" / "a.mp4"), u8(root / "src" / "b.png"), u8(root / "src" / "none.mov")}, project));
    REQUIRE_FALSE(c.start({}, project)); // one collect at a time
    auto r = wait_result(c);
    REQUIRE(r);
    REQUIRE_FALSE(r->cancelled);
    REQUIRE(r->failed.empty());
    REQUIRE(r->done.size() == 2);
    REQUIRE(r->plan.missing.size() == 1);
    REQUIRE(fs::file_size(root / "set" / "live_media" / "a.mp4") == 3'000'000);
    REQUIRE(fs::exists(root / "set" / "live_media" / "b.png"));
    REQUIRE_FALSE(fs::exists(root / "set" / "live_media" / "a.mp4.part"));
    REQUIRE(c.status().state == app::MediaCollector::State::Idle);

    // Again: the copies are reused, nothing is copied twice.
    REQUIRE(c.start({u8(root / "src" / "a.mp4")}, project));
    r = wait_result(c);
    REQUIRE(r);
    REQUIRE(r->done.size() == 1);
    REQUIRE(r->done[0].reuse);
    REQUIRE(r->plan.bytes_to_copy == 0);

    // Cancel before the worker gets going: nothing is half-written.
    std::ofstream(root / "src" / "c.mp4", std::ios::binary) << std::string(1000, 'c');
    REQUIRE(c.start({u8(root / "src" / "c.mp4")}, project));
    c.cancel();
    r = wait_result(c);
    REQUIRE(r);
    if (r->cancelled) {
        REQUIRE(r->done.empty());
        REQUIRE_FALSE(fs::exists(root / "set" / "live_media" / "c.mp4.part"));
    }

    fs::remove_all(root, ec);
}
