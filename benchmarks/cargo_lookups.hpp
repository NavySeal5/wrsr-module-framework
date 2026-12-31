#pragma once
#include "definitions.hpp"
#include "native_storage.hpp"
#include <chrono>
#include <iostream>
#include <stdexcept>

namespace mbf::bench {
inline int cargo_lookups() {
    using namespace native::storage;
    SiteEffects effects;
    effects.catalog = read_definitions(
        "parts.json", R"({"version":1,"equipment":[{"id":"test:motor","category":"test:rack","slots":1}]})",
        "test");
    effects.active = {{"test:motor", 1}};
    const auto add = [&](const char* id, Direction direction, const char* resource, const char* family) {
        const auto property = direction == Direction::load ? "mbf:loading_speed" : "mbf:unloading_speed";
        effects.modifiers.push_back(
            {"test", id, "test:motor", property, "mbf:additive", .25, false, {resource, family, {}, {}}});
    };
    add("test:coal", Direction::load, "coal", "");
    add("test:stone", Direction::load, "", "aggregate");
    add("test:all", Direction::unload, "", "");
    add("test:tank", Direction::unload, "", "water");
    add("test:bin", Direction::unload, "", "waste");
    add("test:car", Direction::unload, "", "vehicles");
    const auto snapshot = std::move(effects).freeze();
    struct Query {
        Direction direction;
        std::string_view resource;
        unsigned kind;
        Cargo cargo;
        float expected;
    };
    constexpr Query queries[]{
        {Direction::load, "coal", 2, Cargo::item, 6},   {Direction::load, "coal", 11, Cargo::item, 5},
        {Direction::load, "gravel", 2, Cargo::item, 5}, {Direction::load, "steel", 1, Cargo::item, 4},
        {Direction::unload, "coal", 2, Cargo::item, 5}, {Direction::unload, "", 15, Cargo::water, 6},
        {Direction::unload, "", 16, Cargo::water, 5},   {Direction::unload, "", 17, Cargo::waste, 6},
        {Direction::unload, "", 10, Cargo::object, 6},  {Direction::load, "", 17, Cargo::waste, 4},
    };
    constexpr unsigned passes = 10000;
    const auto start = std::chrono::steady_clock::now();
    for (unsigned i = 0; i < passes; ++i)
        for (const auto& q : queries)
            if (transfer_step(4, q.direction, q.resource, *snapshot, q.kind, q.cargo) != q.expected)
                throw std::runtime_error("Incorrect cargo budget");
    const auto elapsed = std::chrono::steady_clock::now() - start;
    constexpr auto count = passes * std::size(queries);
    std::cout << "cargo calls=" << count
              << " transfer_ns=" << std::chrono::duration<double, std::nano>(elapsed).count() / count << "\n";
    return 0;
}
} // namespace mbf::bench
