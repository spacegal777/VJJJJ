#include "vjjjj/core/object_id.hpp"

#include <catch2/catch_test_macros.hpp>

#include <unordered_set>

using vjjjj::core::ObjectId;

TEST_CASE("ObjectId::generate yields valid, distinct ids", "[core][object_id]") {
    std::unordered_set<ObjectId> seen;
    for (int i = 0; i < 100000; ++i) {
        const ObjectId id = ObjectId::generate();
        REQUIRE(id.valid());
        REQUIRE(seen.insert(id).second);
    }
}

TEST_CASE("ObjectId hex round trip", "[core][object_id]") {
    const ObjectId id{0x0123456789abcdefULL};
    REQUIRE(id.to_hex() == "0123456789abcdef");
    const auto parsed = ObjectId::from_hex("0123456789abcdef");
    REQUIRE(parsed.has_value());
    REQUIRE(*parsed == id);
}

TEST_CASE("ObjectId::from_hex rejects malformed input", "[core][object_id]") {
    REQUIRE_FALSE(ObjectId::from_hex("").has_value());
    REQUIRE_FALSE(ObjectId::from_hex("0123").has_value());
    REQUIRE_FALSE(ObjectId::from_hex("0123456789ABCDEF").has_value());
    REQUIRE_FALSE(ObjectId::from_hex("0123456789abcdeg").has_value());
    REQUIRE_FALSE(ObjectId::from_hex("0000000000000000").has_value());
}
