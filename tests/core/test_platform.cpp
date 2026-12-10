// Checks the per-platform services behind vjjjj/core/platform.hpp and the clock (MAC_PORT.md step 2).
#include "vjjjj/core/clock.hpp"
#include "vjjjj/core/log.hpp"
#include "vjjjj/core/platform.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cctype>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>

namespace fs = std::filesystem;
using namespace vjjjj::core;

namespace {
fs::path scratch_dir(const char* name) {
    const fs::path d = fs::temp_directory_path() / "vjjjj-tests" / name;
    std::error_code ec;
    fs::remove_all(d, ec);
    fs::create_directories(d);
    return d;
}

std::string read_all(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}
} // namespace

TEST_CASE("The clock is monotonic and its frequency matches real time", "[core][platform]") {
    REQUIRE(qpc_frequency() > 1000);
    const std::int64_t a = qpc_now();
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    const std::int64_t b = qpc_now();
    REQUIRE(b > a);
    const double ms = qpc_to_ms(b - a);
    CHECK(ms >= 45.0);
    CHECK(ms < 1000.0);
}

TEST_CASE("replace_file atomically replaces an existing file", "[core][platform]") {
    const fs::path d = scratch_dir("replace");
    const fs::path target = d / "project.vjjjj";
    const fs::path tmp = d / "project.vjjjj.tmp";
    std::ofstream(target, std::ios::binary) << "old";
    std::ofstream(tmp, std::ios::binary) << "new contents";
    REQUIRE(platform::replace_file(tmp, target).has_value());
    CHECK(read_all(target) == "new contents");
    CHECK_FALSE(fs::exists(tmp));
    // Replacing into a folder that does not exist fails with a message instead of crashing.
    std::ofstream(tmp, std::ios::binary) << "x";
    const auto bad = platform::replace_file(tmp, d / "missing" / "a.vjjjj");
    CHECK_FALSE(bad.has_value());
    CHECK_FALSE(bad.error().empty());
}

TEST_CASE("Local time text has the log prefix format", "[core][platform]") {
    const std::string t = platform::local_time_text();
    REQUIRE(t.size() == 12); // HH:MM:SS.mmm
    CHECK(t[2] == ':');
    CHECK(t[5] == ':');
    CHECK(t[8] == '.');
    for (std::size_t i : {0u, 1u, 3u, 4u, 6u, 7u, 9u, 10u, 11u}) CHECK(std::isdigit(static_cast<unsigned char>(t[i])));
}

TEST_CASE("Per-user folders end in VJJJJ", "[core][platform]") {
    for (const fs::path& p : {platform::user_data_dir(), platform::user_cache_dir(), platform::documents_dir()}) {
        REQUIRE_FALSE(p.empty());
        CHECK(p.filename() == "VJJJJ");
        CHECK(p.is_absolute());
    }
    CHECK(platform::env_path("VJJJJ_SURELY_UNSET_VARIABLE_42").empty());
}

TEST_CASE("The log file receives time-stamped lines and stays readable", "[core][platform]") {
    const fs::path d = scratch_dir("log");
    const fs::path file = d / "vjjjj.log";
    REQUIRE(set_log_file(file));
    VJ_LOG_INFO("hello {}", 42);
    const std::string text = read_all(file); // readable while the logger still has it open
    CHECK(text.find("[vjjjj:info] hello 42") != std::string::npos);
    CHECK(text.size() > 13);
    CHECK(text[2] == ':');
    std::thread([] { platform::set_thread_name("vjjjj.test"); }).join();
}
