#pragma once

#include "inventory.hpp"
#include <cstddef>
#include <stdexcept>

namespace mbf::save {
inline constexpr std::size_t maximum_bytes = 256u * 1024u * 1024u;

struct Snapshot {
    std::string slot;
    std::string native;
    std::string generation;
    bool operator==(const Snapshot&) const = default;
};

struct Record {
    Snapshot snapshot;
    std::string owner;
    std::uint32_t version;
    std::string payload;
    bool operator==(const Record&) const = default;
};

using Files = std::map<std::string, std::string, std::less<>>;
using Versions = std::map<std::string, std::uint32_t, std::less<>>;
using Inventories = std::map<std::string, Inventory, std::less<>>;

[[nodiscard]] std::string encode(const Record& record);
[[nodiscard]] Record decode(std::string_view bytes);

struct UnsupportedFormat : std::invalid_argument {
    UnsupportedFormat() : std::invalid_argument("Unsupported module format. Load with the matching DLL.") {}
};
inline constexpr std::uint32_t inventory_version = 1;
struct OptionalSection {
    std::uint32_t version = 1;
    std::string payload;
    bool operator==(const OptionalSection&) const = default;
};
using OptionalSections = std::map<std::string, OptionalSection, std::less<>>;
struct GridImage {
    std::string instances;
    std::string ports;
    std::string equipment;
    std::string connections{}, maintenance{}, orders{};
    OptionalSections extensions{};
    bool operator==(const GridImage&) const = default;
};
[[nodiscard]] std::string encode_image(const GridImage& image);
[[nodiscard]] GridImage decode_image(std::string_view bytes);

// Opt-in client format. Owner, generation, version, prefix and tail descriptor share a checksum.
// A damaged tail is usable only after the client validates its own independent frames.
struct Segmented {
    Record record;
    std::size_t required;
    bool damaged;
};
[[nodiscard]] std::string encode_segmented(const Record& record, std::size_t required);
[[nodiscard]] Segmented decode_segmented(std::string_view bytes);

// Require an independent reference for the expected generation. A matching pair alone cannot prove freshness.
[[nodiscard]] Files validate_bundle(const Files& files, const Snapshot& expected, const Versions& required,
                                    bool pending);

// Building keys must already have been resolved by the caller. The codec cannot verify native identity.
[[nodiscard]] std::string encode_equipment(const Inventories& inventories);
[[nodiscard]] Inventories decode_equipment(std::string_view bytes);
} // namespace mbf::save
