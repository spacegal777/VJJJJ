#include "vjjjj/core/object_id.hpp"

#include <format>
#include <random>

namespace vjjjj::core {

ObjectId ObjectId::generate() {
    thread_local std::mt19937_64 rng = [] {
        std::random_device rd;
        std::seed_seq seq{rd(), rd(), rd(), rd(), rd(), rd(), rd(), rd()};
        return std::mt19937_64(seq);
    }();
    std::uint64_t v = 0;
    while (v == 0) {
        v = rng();
    }
    return ObjectId{v};
}

std::optional<ObjectId> ObjectId::from_hex(std::string_view hex) {
    if (hex.size() != 16) {
        return std::nullopt;
    }
    std::uint64_t v = 0;
    for (char c : hex) {
        std::uint64_t digit = 0;
        if (c >= '0' && c <= '9') {
            digit = static_cast<std::uint64_t>(c - '0');
        } else if (c >= 'a' && c <= 'f') {
            digit = static_cast<std::uint64_t>(c - 'a' + 10);
        } else {
            return std::nullopt; // uppercase is rejected: the canonical form is lowercase
        }
        v = (v << 4) | digit;
    }
    if (v == 0) {
        return std::nullopt;
    }
    return ObjectId{v};
}

std::string ObjectId::to_hex() const {
    return std::format("{:016x}", value);
}

} // namespace vjjjj::core
