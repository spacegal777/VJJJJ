#include "vjjjj/control/osc.hpp"

#include "vjjjj/core/log.hpp"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <bit>
#include <cstring>

namespace vjjjj::control {
namespace {

std::size_t pad4(std::size_t n) {
    return (n + 3) & ~std::size_t{3};
}

bool read_string(const std::uint8_t* d, std::size_t size, std::size_t& pos, std::string_view& out) {
    const std::size_t start = pos;
    while (pos < size && d[pos] != 0) ++pos;
    if (pos >= size) return false;
    out = std::string_view(reinterpret_cast<const char*>(d + start), pos - start);
    pos = start + pad4(pos - start + 1);
    return pos <= size;
}

std::uint32_t read_u32(const std::uint8_t* d) {
    return (std::uint32_t{d[0]} << 24) | (std::uint32_t{d[1]} << 16) | (std::uint32_t{d[2]} << 8) | d[3];
}

bool parse_message(const std::uint8_t* d, std::size_t size,
                   const std::function<void(std::string_view, int, float)>& on_value, int depth) {
    if (size >= 8 && std::memcmp(d, "#bundle", 8) == 0) {
        if (depth > 8) return false;
        std::size_t pos = 16; // "#bundle\0" + 8-byte time tag
        while (pos + 4 <= size) {
            const std::uint32_t len = read_u32(d + pos);
            pos += 4;
            if (len > size - pos || !parse_message(d + pos, len, on_value, depth + 1)) return false;
            pos += len;
        }
        return pos == size;
    }
    std::size_t pos = 0;
    std::string_view address, tags;
    if (!read_string(d, size, pos, address) || address.empty() || address[0] != '/') return false;
    if (pos >= size) return true; // message without type tags: allowed, no arguments
    if (!read_string(d, size, pos, tags) || tags.empty() || tags[0] != ',') return false;
    int arg = 0;
    for (std::size_t i = 1; i < tags.size(); ++i) {
        const char t = tags[i];
        switch (t) {
        case 'f':
        case 'i': {
            if (pos + 4 > size) return false;
            const std::uint32_t raw = read_u32(d + pos);
            pos += 4;
            const float v = t == 'f' ? std::bit_cast<float>(raw) : static_cast<float>(static_cast<std::int32_t>(raw));
            on_value(address, arg++, v);
            break;
        }
        case 'd':
        case 'h': {
            if (pos + 8 > size) return false;
            const std::uint64_t raw = (std::uint64_t{read_u32(d + pos)} << 32) | read_u32(d + pos + 4);
            pos += 8;
            const float v = t == 'd' ? static_cast<float>(std::bit_cast<double>(raw)) : static_cast<float>(static_cast<std::int64_t>(raw));
            on_value(address, arg++, v);
            break;
        }
        case 'T': on_value(address, arg++, 1.0f); break;
        case 'F': on_value(address, arg++, 0.0f); break;
        case 'N':
        case 'I': ++arg; break;
        case 's':
        case 'S': {
            std::string_view s;
            if (!read_string(d, size, pos, s)) return false;
            ++arg;
            break;
        }
        case 'b': {
            if (pos + 4 > size) return false;
            const std::uint32_t len = read_u32(d + pos);
            pos += 4 + pad4(len);
            if (pos > size) return false;
            ++arg;
            break;
        }
        default:
            return false; // unknown tag: argument size unknown, stop safely
        }
    }
    return true;
}

} // namespace

bool parse_osc(const std::uint8_t* data, std::size_t size,
               const std::function<void(std::string_view, int, float)>& on_value) {
    if (size == 0 || size % 4 != 0) return false;
    return parse_message(data, size, on_value, 0);
}

std::uint64_t osc_hash(std::string_view address) {
    std::uint64_t h = 1469598103934665603ULL;
    for (unsigned char c : address) h = (h ^ c) * 1099511628211ULL;
    return h == 0 ? 1 : h;
}

void OscState::set(std::string_view address, float value) {
    const std::uint64_t h = osc_hash(address);
    for (std::size_t i = 0; i < kSlots; ++i) {
        Entry& e = entries_[(h + i) % kSlots];
        const std::uint64_t cur = e.hash.load(std::memory_order_acquire);
        if (cur == h || cur == 0) {
            if (cur == 0) {
                const std::size_t n = std::min(address.size(), kMaxAddress - 1);
                std::memcpy(e.address, address.data(), n);
                e.address[n] = 0;
            }
            e.value.store(value, std::memory_order_relaxed);
            e.updates.fetch_add(1, std::memory_order_relaxed);
            if (cur == 0) e.hash.store(h, std::memory_order_release); // publish after the address
            last_slot.store(static_cast<std::uint32_t>((h + i) % kSlots), std::memory_order_relaxed);
            return;
        }
    }
    // Table full: further new addresses are ignored (512 distinct addresses is plenty for a set).
}

float OscState::get(std::uint64_t h) const {
    for (std::size_t i = 0; i < kSlots; ++i) {
        const Entry& e = entries_[(h + i) % kSlots];
        const std::uint64_t cur = e.hash.load(std::memory_order_acquire);
        if (cur == h) return e.value.load(std::memory_order_relaxed);
        if (cur == 0) return 0.0f;
    }
    return 0.0f;
}

float OscState::get(std::string_view address) const {
    return get(osc_hash(address));
}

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
    SetThreadDescription(GetCurrentThread(), L"vjjjj.osc");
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
