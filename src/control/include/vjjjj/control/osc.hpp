#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string_view>
#include <thread>

namespace vjjjj::control {

// Parses an OSC packet (message or bundle, recursively). Calls `on_value` for every float/int/bool
// argument of every message as (address, argument index, value). Returns false on malformed data.
bool parse_osc(const std::uint8_t* data, std::size_t size,
               const std::function<void(std::string_view address, int arg, float value)>& on_value);

[[nodiscard]] std::uint64_t osc_hash(std::string_view address);

// Latest value per OSC address (first argument). Single writer (the OSC thread), many readers.
// Fixed-size open-addressing table: no allocation, no locks.
class OscState {
public:
    static constexpr std::size_t kSlots = 512;
    static constexpr std::size_t kMaxAddress = 64;

    void set(std::string_view address, float value);      // writer thread only
    [[nodiscard]] float get(std::string_view address) const;
    [[nodiscard]] float get(std::uint64_t hash) const;

    struct Entry {
        std::atomic<std::uint64_t> hash{0};
        std::atomic<float> value{0.0f};
        std::atomic<std::uint32_t> updates{0};
        char address[kMaxAddress] = {};
    };
    [[nodiscard]] const std::array<Entry, kSlots>& entries() const { return entries_; }
    std::atomic<std::uint32_t> message_count{0};
    std::atomic<std::uint32_t> last_slot{0};

private:
    std::array<Entry, kSlots> entries_{};
};

class OscReceiver {
public:
    explicit OscReceiver(OscState& state) : state_(state) {}
    ~OscReceiver();
    OscReceiver(const OscReceiver&) = delete;
    OscReceiver& operator=(const OscReceiver&) = delete;

    bool start(std::uint16_t port); // false if the socket cannot be bound
    void stop();
    [[nodiscard]] std::uint16_t port() const { return port_; }
    [[nodiscard]] bool running() const { return running_.load(); }

private:
    void thread_main();
    OscState& state_;
    std::uintptr_t socket_ = ~std::uintptr_t{0};
    std::uint16_t port_ = 0;
    std::atomic<bool> running_{false};
    std::thread thread_;
};

} // namespace vjjjj::control
