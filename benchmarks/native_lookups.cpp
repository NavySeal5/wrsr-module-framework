#include "cargo_lookups.hpp"
#include "effects.hpp"
#include "equipment.hpp"
#include "grid.hpp"
#include "native_people_hooks.hpp"
#include "native_production.hpp"
#include "native_status.hpp"
#include "native_utilities.hpp"
#include "recipe_lookups.hpp"
#include <array>
#include <chrono>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <tesmio_api.h>
#include <tuple>
#include <vector>

namespace mbf::native {
void start_inventory(const TsmHost&);
std::string building_anchor(const unsigned char*, std::string_view, uint32_t);
extern "C" float mbf_utility_amount(const void*, utility::Request, float) noexcept;
extern "C" float mbf_indoor_heat(const void*, float) noexcept;
extern "C" float mbf_power_request(const void*, unsigned, float) noexcept;
extern "C" float mbf_factor_step(const void*, uintptr_t, unsigned, float, uintptr_t, uintptr_t) noexcept;
extern "C" int mbf_people_limit(const void*, int, people::Kind) noexcept;
extern "C" std::uint64_t mbf_service_pair(const void*, int, int) noexcept;
} // namespace mbf::native

namespace {
using namespace mbf;
using namespace mbf::native;
using Site = std::array<unsigned char, 0xe00>;
constexpr char asset[] = "bench_factory";
constexpr unsigned type = 6;
constexpr unsigned jobs = 100;
constexpr unsigned ratio = 4;
void check(bool valid, const char* message) {
    if (!valid)
        throw std::runtime_error(message);
}
template <class T> void put(auto& bytes, size_t offset, T value) {
    std::memcpy(bytes.data() + offset, &value, sizeof(value));
}
void quiet(const char*, ...) {}
size_t fieldChecks{};
constexpr MbfGridPart parts[]{{"bench:desk", "Desk", "Staff and service", nullptr, 1},
                              {"bench:tap", "Tap", "Water", nullptr, 1},
                              {"bench:drain", "Drain", "Sewage", nullptr, 1},
                              {"bench:insulation", "Insulation", "Heat", nullptr, 1},
                              {"bench:filter", "Filter", "Pollution", nullptr, 1},
                              {"bench:sorter", "Sorter", "Waste", nullptr, 1}};
unsigned modules = 1;
void setup(bool compare) {
    // Only the synthetic placement and ID fields require loader accessibility.
    // The host has no executable and cannot install any hooks.
    static TsmHost host{};
    host.log = quiet;
    host.readablePtr = [](const void* p, size_t bytes) -> int {
        ++fieldChecks;
        return p && bytes > 0;
    };
    start_inventory(host);
    grid::clear();
    constexpr char json[] = R"({"version":1,"equipment":[
    {"id":"bench:desk","category":"bench:staff","slots":1,"effects":[
      {"id":"bench:jobs","property":"mbf:worker_slots","group":"mbf:additive","value":0.25},
      {"id":"bench:service","property":"mbf:service_slots","group":"mbf:additive","value":0.5}]}]})";
    auto* effects = mbfEffects(&equipment_service());
    check(effects && effects->loadEquipment("bench", json, sizeof(json) - 1) == MBF_OK,
          "Cannot load equipment");
    // Keep the entire catalog and slot count fixed across module-count comparisons.
    if (compare) {
        constexpr char extra[] = R"({"version":1,"equipment":[
          {"id":"bench:tap","category":"bench:staff","slots":1,"effects":[
            {"id":"bench:water","property":"mbf:water_consumption","group":"mbf:additive","value":-0.25}]},
          {"id":"bench:drain","category":"bench:staff","slots":1,"effects":[
            {"id":"bench:sewage","property":"mbf:sewage_production","group":"mbf:additive","value":-0.25}]},
          {"id":"bench:insulation","category":"bench:staff","slots":1,"effects":[
            {"id":"bench:heat","property":"mbf:heating_consumption","group":"mbf:additive","value":-0.25}]},
          {"id":"bench:filter","category":"bench:staff","slots":1,"effects":[
            {"id":"bench:air","property":"mbf:pollution_production","group":"mbf:additive","value":-0.25}]},
          {"id":"bench:sorter","category":"bench:staff","slots":1,"effects":[
            {"id":"bench:waste","property":"mbf:waste_production","group":"mbf:additive","value":-0.25}]}]})";
        check(effects->loadEquipment("bench", extra, sizeof(extra) - 1) == MBF_OK,
              "Cannot load utility equipment");
        report(Route::heat, true);
    }
    const unsigned capacity = compare ? static_cast<unsigned>(std::size(parts)) : 1;
    MbfBuildingGroup group{"bench:staff", "Staff", capacity, 0, nullptr};
    MbfBuildingProfile profile{sizeof(profile), type, asset, 1, &group};
    check(grid::configure_package(&profile, parts, capacity, nullptr, nullptr, 1) == MBF_OK,
          "Cannot register building");
    grid::enable_installation(false);
    // Exercise the real read helpers with synthetic records. Do not install hooks.
    mbf::production::set_installer([]() noexcept -> uint32_t { return MBF_PRODUCTION_SCALING; });
    mbf::production::require();
    mbf::native::production::use_grid();
    for (auto route : {Route::workforce, Route::factory_staff, Route::services, Route::load})
        report(route, true);
}
using Buildings = std::vector<const unsigned char*>;
void measure(const Buildings& sites, size_t equipped) {
    const auto run = [&](const char* label, auto fn, uint64_t empty, uint64_t active, unsigned passes = 50) {
        const auto start = std::chrono::steady_clock::now();
        uint64_t total{};
        for (unsigned pass = 0; pass < passes; ++pass)
            for (const auto& site : sites)
                total += fn(site);
        const auto elapsed = std::chrono::steady_clock::now() - start;
        const auto calls = sites.size() * passes;
        check(total == (empty * (sites.size() - equipped) + active * equipped) * passes, label);
        std::cout << " " << label << "_ns="
                  << std::chrono::duration<double, std::nano>(elapsed).count() / static_cast<double>(calls);
    };
    const auto lookup = [](const auto* building) { return site_effects(building) ? 1u : 0u; };
    std::cout << "sites=" << sites.size() << " installed=" << (equipped == sites.size())
              << " equipped=" << equipped;
    fieldChecks = 0;
    run("first_lookup", lookup, 0, 1, 1);
    run("warm_lookup", lookup, 0, 1);
    run(
        "worker",
        [](const auto* building) {
            return static_cast<unsigned>(mbf_people_limit(building, jobs, people::Kind::worker));
        },
        jobs, 125);
    if (equipped == sites.size()) {
        // A staff selection needs both role limits and the current value at 80% of the design.
        run(
            "staff_selection",
            [](const auto* building) {
                const auto [workers, experts] = people::staff_limits(building, jobs, 20);
                const auto current = people::project_staff(80, jobs, workers);
                return workers == 125 && experts == 20 && current == 100;
            },
            0, 1);
    }
    run(
        "service_pair", [](const auto* building) { return mbf_service_pair(building, ratio, jobs); },
        (uint64_t{jobs} << 32) | ratio, (uint64_t{125} << 32) | 6u);
    if (modules >= 3) {
        run(
            "water",
            [](const auto* b) {
                return static_cast<unsigned>(mbf_utility_amount(b, utility::Request::water, 4.f));
            },
            4, 3);
        run(
            "sewage",
            [](const auto* b) {
                return static_cast<unsigned>(mbf_utility_amount(b, utility::Request::sewage, 4.f));
            },
            4, 3);
    }
    if (modules == 6) {
        run(
            "heat", [](const auto* b) { return static_cast<unsigned>(mbf_indoor_heat(b, 4.f)); }, 4, 3);
        for (auto [label, property, bit] :
             {std::tuple{"air", property_keys::pollution_production, queries::air},
              std::tuple{"waste", property_keys::waste_production, queries::waste}}) {
            run(
                label,
                [&](const auto* b) {
                    const auto snapshot = site_effects(b, bit);
                    return snapshot ? static_cast<unsigned>(snapshot->resolve_base(property, 1) * 4) : 4u;
                },
                4, 3);
        }
    }
    check(equipped ? fieldChecks > 0 : fieldChecks == 0, "Unexpected lifetime checks");
    fieldChecks = 0;
    run(
        "lighting", [](const auto* b) { return mbf_power_request(b, 0, 1.f) == 1.f; }, 1, 1);
    run(
        "production",
        [](const auto* b) {
            using namespace mbf::native::production;
            return tick_amount(mbf::production::sources(), b, 1.f, tickCall + 5) == 1.f;
        },
        1, 1);
    std::array<unsigned char, 0x1760> vehicle{};
    std::array<unsigned char, 0x8660> def{};
    put(vehicle, 0x1748, def.data());
    put(def, 0x2b8, 1u);
    std::array<unsigned char, 16> row{};
    const unsigned char* slots[]{row.data(), row.data() + row.size()};
    run(
        "cargo",
        [&](const auto* b) {
            return mbf_factor_step(b, reinterpret_cast<uintptr_t>(vehicle.data()), 0, 1.f,
                                   reinterpret_cast<uintptr_t>(slots), 0) == 1.f;
        },
        1, 1);
    check(fieldChecks == 0, "Unrelated request checked a building lifetime");
    std::cout << "\n";
}
} // namespace
int main(int argc, char** argv) try {
    if (argc == 2 && std::string_view(argv[1]) == "--cargo")
        return mbf::bench::cargo_lookups();
    if (argc == 2 && std::string_view(argv[1]) == "--recipe")
        return mbf::bench::recipe_lookups();
    const bool split = (argc == 3 || argc == 4) && std::string_view(argv[2]) == "--split";
    const bool mixed = split || (argc == 3 && std::string_view(argv[2]) == "--mixed");
    if (argc != 2 && !mixed)
        return 2;
    const auto count = std::stoi(argv[1]);
    if (count < 1 || count > 10000 || (mixed && count % 10 != 0))
        return 2;
    if (argc == 4) {
        modules = static_cast<unsigned>(std::stoi(argv[3]));
        if (modules != 1 && modules != 3 && modules != 6)
            return 2;
    }
    setup(argc == 4);
    std::array<unsigned char, 0xb00> design{};
    std::memcpy(design.data(), asset, sizeof(asset));
    put(design, 0x368, type);
    put(design, 0xa1c, jobs);
    put(design, 0xa20, 20);
    put(design, 0xa24, ratio);
    // Hold the native type and base values constant. Only one design has a profile.
    auto other = design;
    constexpr char otherAsset[] = "bench_unmatched";
    std::memcpy(other.data(), otherAsset, sizeof(otherAsset));
    if (split)
        check(grid::has_profile(asset) && !grid::has_profile(otherAsset), "Unexpected profile match");
    const auto unmatched = [split](size_t i) { return split && i % 10 >= 3; };
    std::vector<Site> sites(static_cast<size_t>(count));
    for (unsigned i = 0; i < sites.size(); ++i) {
        auto& site = sites[i];
        put(site, 0, i + 1);
        put(site, 0x318, unmatched(i) ? other.data() : design.data());
        put(site, 0x320, 1.f);
        put(site, 0x350, static_cast<float>(i));
        put(site, 0x358, 12.f);
        put(site, 0x35c, 1.f);
        put(site, 0xdec, jobs);
    }
    Buildings all, empty, equipped, unprofiled;
    for (size_t i = 0; i < sites.size(); ++i) {
        all.push_back(sites[i].data());
        if (unmatched(i))
            unprofiled.push_back(sites[i].data());
        else if (mixed && i % 10 != 0)
            empty.push_back(sites[i].data());
        else
            equipped.push_back(sites[i].data());
    }
    if (split) {
        std::cout << "unmatched_baseline ";
        measure(unprofiled, 0);
    }
    std::cout << "baseline ";
    measure(mixed ? empty : all, 0);
    const unsigned stride = mixed ? 10 : 1;
    for (unsigned i = 0; i < sites.size(); i += stride) {
        const auto anchor = building_anchor(sites[i].data(), asset, type);
        for (unsigned slot = 0; slot < modules; ++slot) {
            const auto view = grid::view({asset, static_cast<float>(i), 12}, type, anchor);
            check(view && grid::change(*view, slot, parts[slot].id), "Cannot install module");
        }
        if (i == 0 && sites.size() > 1) {
            fieldChecks = 0;
            check(mbf_people_limit(sites[1].data(), jobs, people::Kind::worker) == jobs && !fieldChecks,
                  "Empty neighbour inherited worker checks");
        }
    }
    if (split) {
        std::cout << "unmatched ";
        measure(unprofiled, 0);
    }
    if (mixed) {
        std::cout << "empty ";
        measure(empty, 0);
    }
    const auto measureEquipped = [&] {
        std::cout << "equipped ";
        measure(equipped, equipped.size());
    };
    if (argc == 4)
        measureEquipped();
    if (mixed) {
        std::cout << "mixed ";
        measure(all, equipped.size());
    }
    if (argc != 4)
        measureEquipped();
    if (mixed) {
        // Opening the panel creates a store even when the player installs nothing.
        for (unsigned i = 0; i < sites.size(); ++i) {
            if (i % stride == 0 || unmatched(i))
                continue;
            const auto anchor = building_anchor(sites[i].data(), asset, type);
            check(grid::view({asset, static_cast<float>(i), 12}, type, anchor) != nullptr,
                  "Cannot view site");
        }
        std::cout << "viewed_empty ";
        measure(empty, 0);
    }
    for (unsigned i = 0; i < sites.size(); i += stride) {
        const auto anchor = building_anchor(sites[i].data(), asset, type);
        for (unsigned slot = modules; slot > 0; --slot) {
            const auto view = grid::view({asset, static_cast<float>(i), 12}, type, anchor);
            check(view && grid::change(*view, slot - 1, {}), "Cannot remove module");
        }
    }
    if (split) {
        std::cout << "unmatched_removed ";
        measure(unprofiled, 0);
    }
    std::cout << "removed ";
    measure(mixed ? empty : all, 0);
    grid::clear();
} catch (const std::exception& e) {
    std::cerr << e.what() << "\n";
    return 1;
}
