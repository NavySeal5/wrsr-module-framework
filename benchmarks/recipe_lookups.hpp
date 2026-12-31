#pragma once
#include "native_production.hpp"
#include "selectors.hpp"
#include <array>
#include <chrono>
#include <iostream>
#include <stdexcept>

namespace mbf::bench {
inline int recipe_lookups() {
    using namespace native::production;
    struct Entry {
        float amount;
        std::uint32_t padding;
        const char* resource;
        std::array<unsigned char, 24> data{};
    };
    static_assert(sizeof(Entry) == 0x28);
    struct Result {
        std::uint64_t pad;
        Entry* first;
        Entry* last;
    };
    constexpr Entry original[] = {{4, 0, "steel"}, {2, 0, "boards"},   {-4, 0, "coal"},
                                  {-2, 0, "iron"}, {-4, 0, "eletric"}, {1, 0, "eletric"}};
    constexpr float expected[]{6, 2, -3, -2, -1.5F, 1};
    RecipeEffects effects;
    effects.ratios[0]["steel"] = 1.5;
    effects.flats[1]["coal"] = -1.;
    effects.ratios[2]["eletric"] = .75;
    Designs designs;
    for (unsigned i = 0; i < 1000; ++i) {
        const auto asset = "bench_" + std::to_string(i);
        designs.emplace(
            asset,
            design_facts(asset, "vanilla",
                         "$TYPE_FACTORY\n$PRODUCTION steel 4\n$PRODUCTION boards 2\n$CONSUMPTION coal 4\n"
                         "$CONSUMPTION iron 2\n$CONSUMPTION_PER_SECOND eletric 4\n$PRODUCTION eletric 1\n"));
    }
    publish_selectors({}, std::move(designs));
    constexpr unsigned passes = 200000;
    const auto start = std::chrono::steady_clock::now();
    for (unsigned i = 0; i < passes; ++i) {
        auto entries = std::to_array(original);
        Result result{0, entries.data(), entries.data() + entries.size()};
        const auto* power = entries[4].resource;
        scale_resources(&result, effects, "bench_527", power, .5F);
        for (size_t j = 0; j < entries.size(); ++j)
            if (entries[j].amount != expected[j])
                throw std::runtime_error("Incorrect recipe result");
    }
    const auto elapsed = std::chrono::steady_clock::now() - start;
    std::cout << "recipe calls=" << passes
              << " recipe_ns=" << std::chrono::duration<double, std::nano>(elapsed).count() / passes << "\n";
    return 0;
}
} // namespace mbf::bench
