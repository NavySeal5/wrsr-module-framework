#include "slot_validation.hpp"
#include <benchmark/benchmark.h>

namespace {
void check_equipment_candidates(benchmark::State& state) {
    constexpr std::uint32_t capacity = 24;
    constexpr std::uint32_t candidates = 4;
    for (auto _ : state) {
        for (std::uint32_t occupied = 0; occupied <= capacity; ++occupied) {
            for (std::uint32_t slots = 1; slots <= candidates; ++slots) {
                auto result = mbf::check_slots(capacity, occupied, slots);
                benchmark::DoNotOptimize(result);
            }
        }
    }
    state.SetItemsProcessed(state.iterations() * (capacity + 1) * candidates);
}
BENCHMARK(check_equipment_candidates);
} // namespace
