#include "save_codec.hpp"
#include <catch2/catch_test_macros.hpp>
#include <limits>
#include <stdexcept>

namespace {
using namespace mbf;
using namespace mbf::save;
const Snapshot original{"slot_a", "native_0", "first"};
const Versions pair_versions{{"framework", 1}, {"client", 3}};

Files paired(const Snapshot& snapshot) {
    return {{"framework", encode({snapshot, "framework", 1, "equipment"})},
            {"client", encode({snapshot, "client", 3, "simulation"})}};
}

TEST_CASE("An independent event generation detects stale pairs even when native state repeats") {
    const auto old = paired(original);
    for (const auto* native : {"native_1", "native_0"}) {
        const Snapshot next{"slot_a", native, "next"};
        const auto files = paired(next);
        REQUIRE(validate_bundle(files, next, pair_versions, false) ==
                Files{{"framework", "equipment"}, {"client", "simulation"}});
        REQUIRE_THROWS_AS(validate_bundle(old, next, pair_versions, false), std::invalid_argument);
        for (const auto* role : {"framework", "client"}) {
            auto broken = files;
            broken[role] = old.at(role);
            REQUIRE_THROWS_AS(validate_bundle(broken, next, pair_versions, false), std::invalid_argument);
            broken.erase(role);
            REQUIRE_THROWS_AS(validate_bundle(broken, next, pair_versions, false), std::invalid_argument);
        }
        auto swapped = files;
        std::swap(swapped["framework"], swapped["client"]);
        REQUIRE_THROWS_AS(validate_bundle(swapped, next, pair_versions, false), std::invalid_argument);
        REQUIRE_THROWS_AS(validate_bundle(files, {"slot_b", native, "next"}, pair_versions, false),
                          std::invalid_argument);
        REQUIRE_THROWS_AS(validate_bundle(files, next, pair_versions, true), std::invalid_argument);
        REQUIRE_THROWS_AS(validate_bundle(files, next, {{"framework", 1}, {"client", 2}}, false),
                          std::invalid_argument);
    }
}

TEST_CASE("A framework-only save accepts an independently versioned payload without other plugins") {
    const Record record{original, "framework", 2, std::string("abc\0\xff", 5)};
    const auto bytes = encode(record);
    REQUIRE(decode(bytes) == record);
    REQUIRE(validate_bundle({{"framework", bytes}}, original, {{"framework", 2}}, false).at("framework") ==
            record.payload);
    REQUIRE_THROWS_AS(validate_bundle({}, original, {}, false), std::invalid_argument);
    REQUIRE_THROWS_AS(encode({original, "framework", 0, ""}), std::invalid_argument);
    REQUIRE_THROWS_AS(encode({{"slot_a", "n", ""}, "framework", 1, ""}), std::invalid_argument);
    REQUIRE_THROWS_AS(encode({original, std::string("a\0b", 3), 1, ""}), std::invalid_argument);
}

TEST_CASE("All single-byte changes and all truncated prefixes fail validation") {
    const auto bytes = encode({original, "framework", 1, "opaque payload"});
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        auto damaged = bytes;
        damaged[i] ^= 1;
        REQUIRE_THROWS_AS(decode(damaged), std::invalid_argument);
        REQUIRE_THROWS_AS(decode(std::string_view(bytes).substr(0, i)), std::invalid_argument);
    }
    REQUIRE_THROWS_AS(decode(bytes + "x"), std::invalid_argument);
    REQUIRE_THROWS_AS(decode(encode_equipment({})), std::invalid_argument);
    REQUIRE_THROWS_AS(decode_equipment(bytes), std::invalid_argument);
}

TEST_CASE("Equipment round trips preserve missing definitions, conditions and serial numbers") {
    const auto id = std::numeric_limits<InstanceId>::max() - 3;
    const Installed lost{id,
                         "absent:device",
                         "host:large",
                         4,
                         "Unknown module",
                         .123456789012345,
                         std::string("a\0b", 3),
                         std::string("\x01\0\xff", 3)};
    const Installed known{5, "host:drive", "host:small", 1, "Pump", .99, "enabled", ""};
    Inventories before;
    before.emplace("instance_b", Inventory({lost, known}, id + 1));
    before.emplace("instance_a", Inventory({}, 18));
    const auto encoded = encode_equipment(before);
    const auto envelope = encode({original, "framework", 1, encoded});
    const auto bundle = validate_bundle({{"framework", envelope}}, original, {{"framework", 1}}, false);
    auto after = decode_equipment(bundle.at("framework"));
    REQUIRE(after.at("instance_a").last_serial() == 18);
    REQUIRE(after.at("instance_b").last_serial() == id + 1);
    REQUIRE(after.at("instance_b").records() == before.at("instance_b").records());
    REQUIRE(after.at("instance_b").occupied("host:large") == 4);
    REQUIRE(after.at("instance_b").operation({}, {}, {}, id).reason == Reason::missing_definition);
    REQUIRE(encode_equipment(after) == encoded);
    REQUIRE(decode_equipment(encode_equipment({})).empty());
    REQUIRE_THROWS_AS(encode_equipment({{"", Inventory{}}}), std::invalid_argument);
    auto corrupt = encoded;
    corrupt[12] ^= 1;
    REQUIRE_THROWS_AS(decode_equipment(corrupt), std::invalid_argument);
}
// Independent bit-by-bit CRC for malformed fixtures with valid outer checksums.
std::string with_checksum(std::string body) {
    std::uint32_t crc = 0xffffffffu;
    for (char value : body) {
        crc ^= static_cast<unsigned char>(value);
        for (int bit = 0; bit < 8; ++bit) {
            const bool last = (crc & 1u) != 0;
            crc >>= 1;
            if (last) {
                crc ^= 0xedb88320u;
            }
        }
    }
    crc = ~crc;
    for (unsigned shift = 0; shift < 32; shift += 8) {
        body.push_back(static_cast<char>((crc >> shift) & 255u));
    }
    return body;
}

TEST_CASE("Section versions and required flags are independent of the container") {
    GridImage image{"MBFA1 0 0", "MBFP1\n", encode_equipment({})};
    image.extensions["statistics"] = {7, std::string("a\0b", 3)};
    const auto encoded = encode_image(image);
    CHECK(encode_image(decode_image(encoded)) == encoded);
    auto body = encoded.substr(0, encoded.size() - 4);
    const auto stats = body.find("statistics");
    const auto orders = body.find("orders");
    REQUIRE(stats != std::string::npos);
    REQUIRE(orders != std::string::npos);
    SECTION("Unknown required section") {
        body[stats + 10 + 4] = 1;
    }
    SECTION("Unknown flag") {
        body[stats + 10 + 4] = 2;
    }
    SECTION("Zero version") {
        body[stats + 10] = 0;
    }
    SECTION("Unsupported version on an empty known section") {
        body[orders + 6] = 2;
    }
    SECTION("Required section marked optional") {
        body[orders + 6 + 4] = 0;
    }
    SECTION("Missing required section") {
        body.erase(orders - 4, stats - orders);
        body[4] = 6;
    }
    SECTION("Duplicate name") {
        body.append(body.substr(stats - 4));
        body[4] = 8;
    }
    SECTION("Excessive count") {
        body[5] = 5;
    }
    CHECK_THROWS(decode_image(with_checksum(body)));
}

TEST_CASE("Module state has its own version") {
    Installed item{1, "host:pump", "host:slot", 1, "Pump", 1, {}, "data"};
    auto data = encode_equipment({{"key", Inventory({item}, 1)}});
    CHECK(decode_equipment(data).at("key").records().front().stateVersion == 1);
    data.resize(data.size() - 4);
    data[data.size() - 4] = 2;
    CHECK_THROWS_AS(decode_equipment(with_checksum(data)), UnsupportedFormat);
    item.stateVersion = 2;
    CHECK_THROWS_AS(encode_equipment({{"key", Inventory({item}, 1)}}), UnsupportedFormat);
}

TEST_CASE("A valid checksum cannot hide malformed lengths, repeated identities or a truncated payload") {
    const auto full = encode({original, "framework", 1, "sample"});
    const auto body = full.substr(0, full.size() - 4);
    REQUIRE(with_checksum(body) == full);
    for (std::size_t length = 0; length < body.size(); ++length) {
        REQUIRE_THROWS_AS(decode(with_checksum(body.substr(0, length))), std::invalid_argument);
    }
    auto oversized = body;
    oversized.replace(4, 4, 4, static_cast<char>(255));
    REQUIRE_THROWS_AS(decode(with_checksum(oversized)), std::invalid_argument);
    REQUIRE_THROWS_AS(decode(with_checksum(body + "unread")), std::invalid_argument);
    auto inventory = encode_equipment({{"unique-a", Inventory{}}, {"unique-b", Inventory{}}});
    inventory.resize(inventory.size() - 4);
    const auto position = inventory.find("unique-b");
    REQUIRE(position != std::string::npos);
    inventory.replace(position, 8, "unique-a");
    REQUIRE_THROWS_AS(decode_equipment(with_checksum(inventory)), std::invalid_argument);
    inventory.replace(4, 4, 4, static_cast<char>(255));
    REQUIRE_THROWS_AS(decode_equipment(with_checksum(inventory)), std::invalid_argument);
}

} // namespace
