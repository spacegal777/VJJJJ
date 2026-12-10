#include "vjjjj/core/spsc_queue.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <memory>
#include <thread>

using vjjjj::core::SpscQueue;

TEST_CASE("SpscQueue basic push/pop and capacity", "[core][spsc]") {
    SpscQueue<int, 4> q;
    REQUIRE_FALSE(q.try_pop().has_value());
    REQUIRE(q.try_push(1));
    REQUIRE(q.try_push(2));
    REQUIRE(q.try_push(3));
    REQUIRE(q.try_push(4));
    REQUIRE_FALSE(q.try_push(5)); // full
    REQUIRE(q.try_pop() == 1);
    REQUIRE(q.try_push(5));
    REQUIRE(q.try_pop() == 2);
    REQUIRE(q.try_pop() == 3);
    REQUIRE(q.try_pop() == 4);
    REQUIRE(q.try_pop() == 5);
    REQUIRE_FALSE(q.try_pop().has_value());
}

TEST_CASE("SpscQueue preserves order under concurrent stress", "[core][spsc][stress]") {
    constexpr std::uint64_t kCount = 2'000'000;
    auto q = std::make_unique<SpscQueue<std::uint64_t, 1024>>();

    std::thread producer([&] {
        for (std::uint64_t i = 0; i < kCount;) {
            if (q->try_push(i)) {
                ++i;
            }
        }
    });

    std::uint64_t expected = 0;
    bool in_order = true;
    while (expected < kCount) {
        if (auto v = q->try_pop()) {
            if (*v != expected) {
                in_order = false;
                break;
            }
            ++expected;
        }
    }
    producer.join();
    REQUIRE(in_order);
    REQUIRE(expected == kCount);
}
