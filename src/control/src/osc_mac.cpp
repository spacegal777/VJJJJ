// OSC over UDP with BSD sockets (macOS backend of OscReceiver).
#include "vjjjj/control/osc.hpp"

#include "vjjjj/core/log.hpp"
#include "vjjjj/core/platform.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

namespace vjjjj::control {

OscReceiver::~OscReceiver() {
    stop();
}

bool OscReceiver::start(std::uint16_t port) {
    stop();
    const int s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s < 0) return false;
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (::bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        VJ_LOG_WARN("OSC: cannot bind UDP port {} (in use?)", port);
        ::close(s);
        return false;
    }
    timeval timeout{0, 200000}; // 200 ms: the thread re-checks running_
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    socket_ = static_cast<std::uintptr_t>(s);
    port_ = port;
    running_.store(true);
    thread_ = std::thread([this] { thread_main(); });
    VJ_LOG_INFO("OSC: listening on UDP {}", port);
    return true;
}

void OscReceiver::stop() {
    if (!running_.exchange(false)) return;
    if (thread_.joinable()) thread_.join();
    ::close(static_cast<int>(socket_));
    socket_ = ~std::uintptr_t{0};
}

void OscReceiver::thread_main() {
    core::platform::set_thread_name("vjjjj.osc");
    alignas(4) std::uint8_t buf[65536];
    auto on_value = [this](std::string_view address, int arg, float v) {
        if (arg == 0) state_.set(address, v);
    };
    while (running_.load(std::memory_order_acquire)) {
        const ssize_t n = ::recv(static_cast<int>(socket_), buf, sizeof(buf), 0);
        if (n <= 0) continue; // timeout or error: re-check running_
        if (parse_osc(buf, static_cast<std::size_t>(n), on_value)) {
            state_.message_count.fetch_add(1, std::memory_order_release);
        }
    }
}

} // namespace vjjjj::control
