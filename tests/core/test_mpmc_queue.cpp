#include "vjjjj/core/mpmc_queue.hpp"

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <cstdint>
#include <memory>
#include <thread>
#include <vector>

using vjjjj::core::MpmcQueue;

TEST_CASE("MpmcQueue basic push/pop and capacity", "[core][mpmc]") {
    MpmcQueue<int, 2> q;
    REQUIRE(q.try_push(7));
    REQUIRE(q.try_push(8));
    REQUIRE_FALSE(q.try_push(9));
    REQUIRE(q.try_pop() == 7);
    REQUIRE(q.try_pop() == 8);
    REQUIRE_FALSE(q.try_pop().has_value());
}

TEST_CASE("MpmcQueue delivers every item exactly once with many producers", "[core][mpmc][stress]") {
    constexpr int kProducers = 4;
    constexpr std::uint64_t kPerProducer = 500'000;
    auto q = std::make_unique<MpmcQueue<std::uint64_t, 1024>>();

    std::vector<std::thread> producers;
    for (int p = 0; p < kProducers; ++p) {
        producers.emplace_back([&, p] {
            for (std::uint64_t i = 0; i < kPerProducer;) {
                // Encode producer in the high bits so per-producer ordering can be checked.
                const std::uint64_t v = (static_cast<std::uint64_t>(p) << 48) | i;
                if (q->try_push(v)) {
                    ++i;
                }
            }
        });
    }

    std::vector<std::uint64_t> next(kProducers, 0);
    std::uint64_t received = 0;
    bool fifo_per_producer = true;
    while (received < kProducers * kPerProducer) {
        if (auto v = q->try_pop()) {
            const auto p = static_cast<std::size_t>(*v >> 48);
            const std::uint64_t i = *v & ((1ULL << 48) - 1);
            if (p >= next.size() || i != next[p]) {
                fifo_per_producer = false;
                break;
            }
            ++next[p];
            ++received;
        }
    }
    for (auto& t : producers) {
        t.join();
    }
    REQUIRE(fifo_per_producer);
    REQUIRE(received == kProducers * kPerProducer);
}
