// Scale the native recipe of one building and the two maxima in its window.
// Verified for the executable build of native_section.cpp. See docs/effects.md.
#include "native_production.hpp"
#include "native_hook.hpp"
#include "native_identity.hpp"
#include <array>
#include <atomic>
#include <bit>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <intrin.h>
#include <limits>

namespace mbf::native::production {
namespace {
using mbf::production::Sources;
using Byte = unsigned char;
constexpr std::size_t windowBuilding = 0x240;
constexpr std::size_t inputOffset = 0x898, outputOffset = 0x8C8, rowLimit = 64;
constexpr Byte recipeEntry[]{0x48, 0x8B, 0xC4, 0xF3, 0x0F, 0x11, 0x58, 0x20,
                             0x4C, 0x89, 0x40, 0x18, 0x48, 0x89, 0x50, 0x10};
constexpr Byte treatmentEntry[]{0x48, 0x8B, 0xC4, 0xF3, 0x0F, 0x11, 0x58, 0x20,
                                0x48, 0x89, 0x50, 0x10, 0x55, 0x53, 0x56, 0x57};
constexpr Byte mineTickEntry[]{0x48, 0x8B, 0xC4, 0x57, 0x41, 0x56, 0x41, 0x57,
                               0x48, 0x81, 0xEC, 0x20, 0x01, 0x00, 0x00};
constexpr Byte mineElectricityEntry[]{0x48, 0x89, 0x5C, 0x24, 0x18, 0x48, 0x89, 0x6C,
                                      0x24, 0x20, 0x41, 0x56, 0x48, 0x83, 0xEC, 0x20};
// Recipe result: a vector of entries. A negative amount is an input.
constexpr std::size_t resultFirst = 0x8, resultLast = 0x10, entryStride = 0x28, entryResource = 0x8,
                      entryLimit = 64;
constexpr std::size_t typeOffset = 0x368, subtypeOffset = 0x370;
// Mine record. The history index points to the next slot.
constexpr std::size_t mineOutput = 0xDDC, mineAverage = 0xDE4, mineNext = 0x1350, mineHistory = 0x1354;

bool copy_rows(const List* list, Row* out, std::size_t& count) noexcept {
    __try {
        const auto first = reinterpret_cast<std::uintptr_t>(list->first);
        const auto last = reinterpret_cast<std::uintptr_t>(list->last);
        if (!first || last < first || (last - first) % sizeof(Row) || (last - first) / sizeof(Row) > rowLimit)
            return false;
        count = (last - first) / sizeof(Row);
        std::memcpy(out, list->first, count * sizeof(Row));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
struct Tick {
    const void* building{};
    float factor{1};
    // Framework value only: electricity relative to the native consumption.
    float electricity{1};
    bool framework{};
};
thread_local Tick tick;
thread_local const void* shownBuilding{};

std::atomic<Fallback> fallback{};
bool definition_kind(const Byte* definition, uint32_t& type, uint32_t& subtype) noexcept {
    __try {
        std::memcpy(&type, definition + typeOffset, sizeof(type));
        std::memcpy(&subtype, definition + subtypeOffset, sizeof(subtype));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
struct Values {
    double amount{1}, shownInput{1}, shownOutput{1}, electricity{1};
    bool framework{};
};
bool usable(double value) noexcept {
    return std::isfinite(value) && value >= 0 && value <= FLT_MAX;
}
// A consumer source owns its asset. The framework value applies to all other assets.
bool resolve(Sources& sources, const void* building, const Identity& id, uint32_t purpose,
             Values& out) noexcept {
    if (sources.find(id.asset)) {
        MbfProductionValues values{};
        if (!sources.query(building, id.asset, id.x, id.z, purpose, values))
            return false;
        out = {values.amount, values.shownInput, values.shownOutput, 1, false};
        return true;
    }
    const auto run = fallback.load();
    uint32_t type{}, subtype{};
    mbf::grid::Production value{};
    if (!run || !definition_kind(id.definition, type, subtype) || !run(building, id, type, subtype, value) ||
        !usable(value.amount) || !usable(value.electricity))
        return false;
    // A zero recipe has no electricity input. Mines set their input in a separate call.
    const auto power = type != 7 && static_cast<float>(value.amount) == 0 ? 0.0 : value.electricity;
    out = {value.amount, value.amount, value.amount, power, true};
    return true;
}

struct Chain {
    std::uintptr_t target{};      // Call this after the replacement.
    std::uintptr_t destination{}; // Final code, for the log.
};
HMODULE module_at(std::uintptr_t address) noexcept {
    HMODULE module{};
    return GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                  GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                              std::bit_cast<LPCWSTR>(address), &module)
               ? module
               : nullptr;
}
bool executable(std::uintptr_t address, std::size_t size) noexcept {
    MEMORY_BASIC_INFORMATION m{};
    constexpr DWORD allowed =
        PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    return VirtualQuery(std::bit_cast<const void*>(address), &m, sizeof(m)) == sizeof(m) &&
           m.State == MEM_COMMIT && (m.Protect & allowed) && !(m.Protect & PAGE_GUARD) &&
           address + size <= reinterpret_cast<std::uintptr_t>(m.BaseAddress) + m.RegionSize;
}
// Accept the original target, a loaded module or a relay to the game or a module.
bool chain(const TsmHost& host, unsigned site, unsigned original, Chain& out) noexcept {
    const auto base = reinterpret_cast<std::uintptr_t>(host.exeBase);
    const auto* code = host.exeBase + site;
    if (!host.readablePtr(code, 5) || code[0] != 0xE8)
        return false;
    std::int32_t relative{};
    std::memcpy(&relative, code + 1, sizeof(relative));
    const auto target = base + site + 5 + static_cast<std::intptr_t>(relative);
    const auto in_game = [&](std::uintptr_t address) {
        return address >= base && address - base < host.exeSize;
    };
    out = {target, target};
    if (target == base + original)
        return true;
    if (in_game(target))
        return false;
    if (module_at(target))
        return true;
    constexpr Byte jump[]{0xFF, 0x25, 0, 0, 0, 0};
    constexpr std::size_t relaySize = sizeof(jump) + sizeof(std::uintptr_t);
    const auto* relay = std::bit_cast<const Byte*>(target);
    if (!executable(target, relaySize) || std::memcmp(relay, jump, sizeof(jump)) != 0)
        return false;
    std::memcpy(&out.destination, relay + sizeof(jump), sizeof(out.destination));
    return in_game(out.destination) ? out.destination == base + original
                                    : module_at(out.destination) != nullptr;
}

using Recipe = void* (*)(void*, void*, void*, float);
void* previousRecipe{};
void* previousTreatment{};
void* previousMineTick{};
// A call site scales only after all bindings of its feature are ready.
bool scalingReady{}, minesReady{};
const Byte* image{};
std::size_t imageSize{};
std::uintptr_t caller_rva(const void* address) noexcept {
    return reinterpret_cast<std::uintptr_t>(address) - reinterpret_cast<std::uintptr_t>(image);
}
const void* electricity_resource() noexcept {
    constexpr auto at = worldRva + electricityOffset;
    __try {
        const void* resource{};
        if (image && at + sizeof(resource) <= imageSize)
            std::memcpy(&resource, image + at, sizeof(resource));
        return resource;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}
void* scale_recipe(void* world, void* out, void* building, float amount) {
    const auto caller = caller_rva(_ReturnAddress());
    float electricity = 1;
    if (caller < imageSize && (caller == mineCall + 5 ? minesReady : scalingReady))
        amount = tick_amount(mbf::production::sources(), building, amount, static_cast<unsigned>(caller),
                             &electricity);
    auto* result = std::bit_cast<Recipe>(previousRecipe)(world, out, building, amount);
    if (electricity != 1.F)
        scale_electricity(out, electricity_resource(), electricity);
    return result;
}
// The window also calls this function. It keeps the native amount.
void* scale_treatment(void* world, void* out, void* building, float amount) {
    float electricity = 1;
    if (caller_rva(_ReturnAddress()) == treatmentCall + 5)
        amount = tick_amount(mbf::production::sources(), building, amount, treatmentCall + 5, &electricity);
    auto* result = std::bit_cast<Recipe>(previousTreatment)(world, out, building, amount);
    if (electricity != 1.F)
        scale_electricity(out, electricity_resource(), electricity);
    return result;
}
using MineElectricity = void* (*)(void*, void*, void*);
void* previousMineElectricity{};
void* scale_mine_electricity(void* world, void* building, void* result) {
    const auto caller = caller_rva(_ReturnAddress());
    auto* value = std::bit_cast<MineElectricity>(previousMineElectricity)(world, building, result);
    if (minesReady && caller == mineElectricityCall + 5 && tick.building == building && tick.framework)
        scale_electricity(result, electricity_resource(), tick.electricity);
    return value;
}
using MineTick = void (*)(void*, void*);
void tick_mine(void* world, void* building) {
    tick = {};
    std::bit_cast<MineTick>(previousMineTick)(world, building);
    if (tick.building == building && tick.factor != 1.F)
        correct_output(building, tick.factor);
    tick = {};
}

using Window = std::uintptr_t (*)(void*, void*);
std::uintptr_t previousWindow{};
struct Scope {
    const void* previous = shownBuilding;
    ~Scope() {
        shownBuilding = previous;
    }
};
const void* window_building(const void* window) noexcept {
    __try {
        const void* building{};
        std::memcpy(&building, static_cast<const Byte*>(window) + windowBuilding, sizeof(building));
        return building;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}
std::uintptr_t draw_window(void* world, void* window) {
    const Scope scope;
    shownBuilding = window_building(window);
    return std::bit_cast<Window>(previousWindow)(world, window);
}

// Four register arguments and 14 stack slots. Forward each slot unchanged, except the list.
using Slot = std::uint64_t;
using DrawRow = Slot (*)(void*, float, float, int, const List*, Slot, Slot, Slot, Slot, Slot, Slot, Slot,
                         Slot, Slot, Slot, Slot, Slot, Slot);
std::array<std::uintptr_t, std::size(rowCalls)> previousRow{};
template <std::size_t N>
Slot draw_row(void* world, float x, float y, int count, const List* list, Slot a, Slot b, Slot c, Slot d,
              Slot e, Slot f, Slot g, Slot h, Slot i, Slot j, Slot k, Slot l, Slot m) {
    if (shownBuilding)
        list = shown_list(mbf::production::sources(), shownBuilding, list, electricity_resource());
    return std::bit_cast<DrawRow>(previousRow[N])(world, x, y, count, list, a, b, c, d, e, f, g, h, i, j, k,
                                                  l, m);
}

// The return address selects the call. A redirected call is not the reviewed one.
bool calls_to(const TsmHost& host, unsigned site, unsigned target) noexcept {
    const auto* code = host.exeBase + site;
    std::int32_t relative{};
    if (!host.readablePtr(code, 5) || code[0] != 0xE8)
        return false;
    std::memcpy(&relative, code + 1, sizeof(relative));
    return static_cast<std::int64_t>(site) + 5 + relative == target;
}
// Factories and mines share the recipe hook. Each one has its own call checks.
uint32_t install_recipe(const TsmHost& host) noexcept {
    const bool scaling = calls_to(host, tickCall, recipeRva) && calls_to(host, shortfallCall, recipeRva);
    const bool mines = calls_to(host, mineCall, recipeRva) && calls_to(host, mineTickCall, mineTickRva) &&
                       calls_to(host, mineElectricityCall, mineElectricityRva);
    const bool hooked = (scaling || mines) &&
                        install_chain(&host, recipeRva, recipeEntry, reinterpret_cast<void*>(&scale_recipe),
                                      &previousRecipe, "MBF production scaling");
    scalingReady = scaling && hooked;
    // The detours stay inert until all mine bindings are ready.
    minesReady = mines && hooked &&
                 install_chain(&host, mineElectricityRva, mineElectricityEntry,
                               reinterpret_cast<void*>(&scale_mine_electricity), &previousMineElectricity,
                               "MBF production mine electricity") &&
                 install_chain(&host, mineTickRva, mineTickEntry, reinterpret_cast<void*>(&tick_mine),
                               &previousMineTick, "MBF production mine tick");
    return (scalingReady ? MBF_PRODUCTION_SCALING : 0U) | (minesReady ? MBF_PRODUCTION_MINES : 0U);
}
bool install_treatment(const TsmHost& host) noexcept {
    return calls_to(host, treatmentCall, treatmentRva) &&
           install_chain(&host, treatmentRva, treatmentEntry, reinterpret_cast<void*>(&scale_treatment),
                         &previousTreatment, "MBF production treatment");
}
// Patch all five calls or none.
bool install_window(const TsmHost& host) noexcept {
    struct Patch {
        unsigned site, original;
        const void* callback;
        std::uintptr_t* previous;
        Chain found{};
        Byte* relay{};
        DWORD protection{};
    };
    std::array<Patch, 1 + std::size(rowCalls)> patches{
        {{windowCall, windowRva, std::bit_cast<const void*>(&draw_window), &previousWindow},
         {rowCalls[0], rowRva, std::bit_cast<const void*>(&draw_row<0>), &previousRow[0]},
         {rowCalls[1], rowRva, std::bit_cast<const void*>(&draw_row<1>), &previousRow[1]},
         {rowCalls[2], rowRva, std::bit_cast<const void*>(&draw_row<2>), &previousRow[2]},
         {rowCalls[3], rowRva, std::bit_cast<const void*>(&draw_row<3>), &previousRow[3]}}};
    if (!host.allocNear)
        return false;
    for (auto& p : patches) {
        if (!chain(host, p.site, p.original, p.found)) {
            host.log("ModularFramework production window: unknown call at %X", p.site);
            return false;
        }
        auto* site = host.exeBase + p.site;
        p.relay = host.allocNear(site, 14);
        const auto distance =
            reinterpret_cast<std::intptr_t>(p.relay) - reinterpret_cast<std::intptr_t>(site + 5);
        if (!p.relay || distance < std::numeric_limits<std::int32_t>::min() ||
            distance > std::numeric_limits<std::int32_t>::max())
            return false;
        constexpr Byte jump[]{0xFF, 0x25, 0, 0, 0, 0};
        std::memcpy(p.relay, jump, sizeof(jump));
        std::memcpy(p.relay + sizeof(jump), &p.callback, sizeof(p.callback));
        FlushInstructionCache(GetCurrentProcess(), p.relay, 14);
    }
    std::size_t open = 0;
    while (open < patches.size() && VirtualProtect(host.exeBase + patches[open].site, 5,
                                                   PAGE_EXECUTE_READWRITE, &patches[open].protection))
        ++open;
    const bool all = open == patches.size();
    for (auto& p : patches) {
        if (!all)
            break;
        auto* site = host.exeBase + p.site;
        *p.previous = p.found.target; // Store the target before the call goes live.
        const auto relative = static_cast<std::int32_t>(p.relay - (site + 5));
        std::memcpy(site + 1, &relative, sizeof(relative));
        FlushInstructionCache(GetCurrentProcess(), site, 5);
        host.log("ModularFramework production window chain %X at %p", p.site,
                 std::bit_cast<void*>(p.found.destination));
    }
    while (open > 0) {
        --open;
        DWORD ignored{};
        VirtualProtect(host.exeBase + patches[open].site, 5, patches[open].protection, &ignored);
    }
    return all;
}
} // namespace

void set_fallback(Fallback value) noexcept {
    fallback.store(value);
}

// The recipe scales all entries by the amount. Return the factor that gives the electricity value.
static float correction(const Tick& value, unsigned caller) noexcept {
    // The mine electricity call rewrites the entry. Correct it there.
    if (!value.framework || caller == mineCall + 5 || value.factor == 0)
        return 1;
    const float ratio = value.electricity / value.factor;
    return std::isfinite(ratio) ? ratio : 1;
}

float tick_amount(Sources& sources, const void* building, float amount, unsigned caller,
                  float* electricity) noexcept {
    if (electricity)
        *electricity = 1;
    if (caller == tickCall + 5 || caller == mineCall + 5 || caller == treatmentCall + 5) {
        // Query once for each tick. The factory shortfall call uses the same factor.
        tick = {building};
        sources.seal();
        Identity id;
        Values values;
        if (identify(building, id) && resolve(sources, building, id, MBF_PRODUCTION_TICK, values) &&
            std::isfinite(amount * static_cast<float>(values.amount)))
            tick = {building, static_cast<float>(values.amount), static_cast<float>(values.electricity),
                    values.framework};
        if (electricity)
            *electricity = correction(tick, caller);
        return amount * tick.factor;
    }
    if (caller != shortfallCall + 5 || tick.building != building)
        return amount;
    const auto last = tick;
    tick = {};
    if (electricity)
        *electricity = correction(last, caller);
    return amount * last.factor;
}

void scale_electricity(void* result, const void* electricity, float ratio) noexcept {
    if (!result || !electricity || !std::isfinite(ratio) || ratio < 0)
        return;
    __try {
        auto* bytes = static_cast<Byte*>(result);
        Byte *first{}, *last{};
        std::memcpy(&first, bytes + resultFirst, sizeof(first));
        std::memcpy(&last, bytes + resultLast, sizeof(last));
        const auto begin = reinterpret_cast<std::uintptr_t>(first);
        const auto end = reinterpret_cast<std::uintptr_t>(last);
        if (!begin || end < begin || (end - begin) % entryStride || (end - begin) / entryStride > entryLimit)
            return;
        for (std::size_t offset = 0; offset < end - begin; offset += entryStride) {
            const void* resource{};
            float value{};
            std::memcpy(&resource, first + offset + entryResource, sizeof(resource));
            std::memcpy(&value, first + offset, sizeof(value));
            // Never change an output. A power plant produces electricity.
            if (resource != electricity || !(value < 0))
                continue;
            value *= ratio;
            if (std::isfinite(value))
                std::memcpy(first + offset, &value, sizeof(value));
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void correct_output(void* building, float factor) noexcept {
    __try {
        auto* at = static_cast<Byte*>(building);
        float output{};
        std::int32_t next{};
        std::array<float, 10> history{};
        std::memcpy(&output, at + mineOutput, sizeof(output));
        std::memcpy(&next, at + mineNext, sizeof(next));
        std::memcpy(history.data(), at + mineHistory, sizeof(history));
        if (next < 0 || next >= static_cast<std::int32_t>(history.size()))
            return;
        // The game advanced the index. Correct the slot that it wrote last.
        const auto slot = (static_cast<std::size_t>(next) + history.size() - 1) % history.size();
        output *= factor;
        history[slot] *= factor;
        float sum{};
        for (const auto value : history)
            sum += value;
        const float average = sum / static_cast<float>(history.size());
        if (!std::isfinite(output) || !std::isfinite(history[slot]) || !std::isfinite(average))
            return;
        std::memcpy(at + mineOutput, &output, sizeof(output));
        std::memcpy(at + mineHistory + slot * sizeof(float), &history[slot], sizeof(float));
        std::memcpy(at + mineAverage, &average, sizeof(average));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

const List* shown_list(Sources& sources, const void* building, const List* list,
                       const void* electricity) noexcept {
    // The draw call can keep a pointer for one frame. Keep one copy for each side.
    thread_local std::array<std::array<Row, rowLimit>, 2> rows;
    thread_local std::array<List, 2> copies;
    sources.seal();
    Identity id;
    if (!list || !identify(building, id))
        return list;
    const bool input = reinterpret_cast<const Byte*>(list) == id.definition + inputOffset;
    const bool output = reinterpret_cast<const Byte*>(list) == id.definition + outputOffset;
    Values values;
    std::size_t count{};
    const std::size_t side = output ? 1 : 0;
    if ((!input && !output) || !resolve(sources, building, id, MBF_PRODUCTION_DISPLAY, values) ||
        !copy_rows(list, rows[side].data(), count))
        return list;
    const auto ratio = static_cast<float>(input ? values.shownInput : values.shownOutput);
    for (std::size_t i = 0; i < count; ++i) {
        const bool power = input && values.framework && electricity && rows[side][i].resource == electricity;
        rows[side][i].amount *= power ? static_cast<float>(values.electricity) : ratio;
        if (!std::isfinite(rows[side][i].amount))
            return list;
    }
    copies[side] = {rows[side].data(), rows[side].data() + count, rows[side].data() + count};
    return &copies[side];
}

uint32_t install(const TsmHost& host) noexcept {
    scalingReady = minesReady = false;
    if (!host.exeBase || host.exeSize != 0xAE9000 || !host.readablePtr || !host.log)
        return 0;
    image = host.exeBase;
    imageSize = host.exeSize;
    uint32_t features = install_recipe(host);
    if (!(features & MBF_PRODUCTION_SCALING))
        host.log("ModularFramework production scaling disabled: unknown binding or hook failure");
    if (!(features & MBF_PRODUCTION_MINES))
        host.log("ModularFramework production mines disabled: unknown binding or hook failure");
    if (install_treatment(host))
        features |= MBF_PRODUCTION_TREATMENT;
    else
        host.log("ModularFramework production treatment disabled: unknown binding or hook failure");
    if (install_window(host))
        features |= MBF_PRODUCTION_SHOWN;
    else
        host.log("ModularFramework production window disabled: unknown binding or hook failure");
    host.log("ModularFramework production features=%u", features);
    return features;
}
} // namespace mbf::native::production
