#include "vjjjj/core/triple_buffer.hpp"

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <cstdint>
#include <thread>

using vjjjj::core::TripleBuffer;

namespace {
struct Pair {
    std::uint64_t a = 0;
    std::uint64_t b = 0;
};
} // namespace

TEST_CASE("TripleBuffer single-threaded semantics", "[core][triple_buffer]") {
    TripleBuffer<int> tb(0);
    REQUIRE_FALSE(tb.update());
    tb.write_buffer() = 5;
    tb.publish();
    REQUIRE(tb.update());
    REQUIRE(tb.read_buffer() == 5);
    REQUIRE_FALSE(tb.update());
    REQUIRE(tb.read_buffer() == 5);

    tb.write_buffer() = 6;
    tb.publish();
    tb.write_buffer() = 7;
    tb.publish();
    REQUIRE(tb.update());
    REQUIRE(tb.read_buffer() == 7); // latest wins
}

TEST_CASE("TripleBuffer never exposes torn or stale-going-backwards values", "[core][triple_buffer][stress]") {
    TripleBuffer<Pair> tb;
    constexpr std::uint64_t kWrites = 2'000'000;
    std::atomic<bool> done{false};

    std::thread writer([&] {
        for (std::uint64_t i = 1; i <= kWrites; ++i) {
            Pair& p = tb.write_buffer();
            p.a = i;
            p.b = i;
            tb.publish();
        }
        done.store(true, std::memory_order_release);
    });

    bool consistent = true;
    std::uint64_t last = 0;
    while (!done.load(std::memory_order_acquire) || tb.update()) {
        tb.update();
        const Pair& p = tb.read_buffer();
        if (p.a != p.b || p.a < last) {
            consistent = false;
            break;
        }
        last = p.a;
    }
    writer.join();
    tb.update();
    REQUIRE(consistent);
    REQUIRE(tb.read_buffer().a == kWrites);
}
