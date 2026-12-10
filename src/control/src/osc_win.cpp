// OSC over UDP with Winsock (Windows backend of OscReceiver).
#include "vjjjj/control/osc.hpp"

#include "vjjjj/core/log.hpp"
#include "vjjjj/core/platform.hpp"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

namespace vjjjj::control {

OscReceiver::~OscReceiver() {
    stop();
}

bool OscReceiver::start(std::uint16_t port) {
    stop();
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return false;
    SOCKET s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) return false;
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (::bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        VJ_LOG_WARN("OSC: cannot bind UDP port {} (in use?)", port);
        closesocket(s);
        return false;
    }
    DWORD timeout_ms = 200;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout_ms), sizeof(timeout_ms));
    socket_ = s;
    port_ = port;
    running_.store(true);
    thread_ = std::thread([this] { thread_main(); });
    VJ_LOG_INFO("OSC: listening on UDP {}", port);
    return true;
}

void OscReceiver::stop() {
    if (!running_.exchange(false)) return;
    if (thread_.joinable()) thread_.join();
    closesocket(static_cast<SOCKET>(socket_));
    socket_ = ~std::uintptr_t{0};
    WSACleanup();
}

void OscReceiver::thread_main() {
    core::platform::set_thread_name("vjjjj.osc");
    alignas(4) std::uint8_t buf[65536];
    auto on_value = [this](std::string_view address, int arg, float v) {
        if (arg == 0) state_.set(address, v);
    };
    while (running_.load(std::memory_order_acquire)) {
        const int n = ::recv(static_cast<SOCKET>(socket_), reinterpret_cast<char*>(buf), sizeof(buf), 0);
        if (n <= 0) continue; // timeout or error: re-check running_
        if (parse_osc(buf, static_cast<std::size_t>(n), on_value)) {
            state_.message_count.fetch_add(1, std::memory_order_release);
        }
    }
}

} // namespace vjjjj::control
