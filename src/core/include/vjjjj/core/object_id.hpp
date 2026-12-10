#pragma once

#include <compare>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace vjjjj::core {

// Stable identity for Document objects (see PROJECT_FORMAT.md §3).
// 64-bit random, serialized as 16 lowercase hex characters. Zero is "invalid".
struct ObjectId {
    std::uint64_t value = 0;

    [[nodiscard]] static ObjectId generate();
    [[nodiscard]] static std::optional<ObjectId> from_hex(std::string_view hex);
    [[nodiscard]] std::string to_hex() const;
    [[nodiscard]] constexpr bool valid() const { return value != 0; }

    friend constexpr auto operator<=>(ObjectId, ObjectId) = default;
};

} // namespace vjjjj::core

template <>
struct std::hash<vjjjj::core::ObjectId> {
    std::size_t operator()(vjjjj::core::ObjectId id) const noexcept {
        return std::hash<std::uint64_t>{}(id.value);
    }
};
