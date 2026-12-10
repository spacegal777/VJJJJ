// Device fence values, the same on every backend: signal() returns increasing values that the
// GPU completes in order, and deferred releases wait for them.
#include "vjjjj/rhi/device.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace vjjjj;

TEST_CASE("Device fence values complete in order", "[rhi][fence]") {
    auto d = rhi::Device::create({.debug_layer = true});
    REQUIRE(d.has_value());
    rhi::Device& device = **d;
    const std::uint64_t first = device.next_signal_value();
    const std::uint64_t a = device.signal();
    const std::uint64_t b = device.signal();
    CHECK(a == first);
    CHECK(b == a + 1);
    CHECK(device.next_signal_value() == b + 1);
    device.wait_cpu(b);
    CHECK(device.completed_value() >= b);
    device.wait_idle();
    CHECK(device.completed_value() == device.next_signal_value() - 1);
    CHECK(device.validation_errors() == 0);
}
