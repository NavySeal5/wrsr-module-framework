// Scale the native recipe of one building and the two maxima in its window.
// Verified for the executable build of native_section.cpp. See docs/effects.md.
#include "native_production.hpp"
#include "native_hook.hpp"
#include "native_identity.hpp"
#include "native_status.hpp"
#include "selectors.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <intrin.h>
#include <limits>
#include <utility>

namespace mbf::native::production {
extern "C" {
void mbf_mine_workday();
void* mbf_mine_resume{};
}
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
constexpr std::size_t subtypeOffset = 0x370;
constexpr Byte workdayEntry[]{0x0F, 0x28, 0xC6, 0xF3, 0x41, 0x0F, 0x59, 0xC1,
                              0xF3, 0x0F, 0x11, 0x86, 0xDC, 0x0D, 0x00, 0x00};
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
    std::shared_ptr<const RecipeEffects> recipe{};
    unsigned caller{};

    bool matches(const void* site, unsigned call) const noexcept {
        return building == site && caller == call + 5;
    }
};
thread_local Tick tick;
// Keep only the name with the recipe for the shortfall call. Do not retain native definition pointers.
using AssetName = std::array<char, sizeof(Identity::asset)>;
thread_local AssetName recipeAsset;
thread_local const void* shownBuilding{};

std::atomic<Fallback> fallback{};
std::atomic<Needed> needed{};
bool has_production(const Sources& sources) noexcept {
    const auto check = needed.load();
    return !check || !sources.empty() || check();
}
bool definition_subtype(const Byte* definition, uint32_t& subtype) noexcept {
    __try {
        std::memcpy(&subtype, definition + subtypeOffset, sizeof(subtype));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
float scale_rows(void* result, const RecipeEffects& effects, const char* asset, bool treatment,
                 const void* measured, const void* power, float ratio) noexcept;
struct Values {
    double amount{1}, shownInput{1}, shownOutput{1}, electricity{1};
    bool framework{};
    std::shared_ptr<const RecipeEffects> recipe{};
    bool treatment{};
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
    const auto type = id.type;
    uint32_t subtype{};
    mbf::grid::Production value{};
    if (!run || !definition_subtype(id.definition, subtype) || !run(building, id, type, subtype, value) ||
        !usable(value.amount) || !usable(value.electricity))
        return false;
    // A zero recipe has no electricity input. Mines set their input in a separate call.
    const auto power = type != 7 && static_cast<float>(value.amount) == 0 ? 0.0 : value.electricity;
    const bool treatment = type == 0x61 || type == 0x62;
    const bool rows = type == 6 || type == 0x11 || type == 0x46 || (type == 7 && subtype != 4) || treatment;
    out = {value.amount, value.amount, value.amount, power, true, rows ? value.recipe : nullptr, treatment};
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
    std::shared_ptr<const RecipeEffects> recipe;
    if (scalingReady && caller == shortfallCall + 5 && tick.matches(building, tickCall))
        recipe = tick.recipe;
    float electricity = 1;
    if (caller < imageSize && (caller == mineCall + 5 ? minesReady : scalingReady))
        amount = tick_amount(mbf::production::sources(), building, amount, static_cast<unsigned>(caller),
                             &electricity);
    if (scalingReady && caller == tickCall + 5 && tick.matches(building, tickCall))
        recipe = tick.recipe;
    // The shortfall path clears the tick. Retain the snapshot until both results use it.
    AssetName asset;
    if (recipe)
        asset = recipeAsset;
    auto* result = std::bit_cast<Recipe>(previousRecipe)(world, out, building, amount);
    if (recipe)
        scale_resources(out, *recipe, asset.data(), electricity != 1.F ? electricity_resource() : nullptr,
                        electricity);
    else if (electricity != 1.F)
        scale_electricity(out, electricity_resource(), electricity);
    return result;
}
// The window also calls this function. It keeps the native amount.
void* scale_treatment(void* world, void* out, void* building, float amount) {
    float electricity = 1;
    std::shared_ptr<const RecipeEffects> recipe;
    if (caller_rva(_ReturnAddress()) == treatmentCall + 5) {
        amount = tick_amount(mbf::production::sources(), building, amount, treatmentCall + 5, &electricity);
        if (tick.matches(building, treatmentCall))
            recipe = tick.recipe;
    }
    AssetName asset;
    if (recipe)
        asset = recipeAsset;
    auto* result = std::bit_cast<Recipe>(previousTreatment)(world, out, building, amount);
    if (recipe)
        scale_rows(out, *recipe, asset.data(), true, nullptr,
                   electricity != 1.F ? electricity_resource() : nullptr, electricity);
    else if (electricity != 1.F)
        scale_electricity(out, electricity_resource(), electricity);
    return result;
}
using MineElectricity = void* (*)(void*, void*, void*);
void* previousMineElectricity{};
void* scale_mine_electricity(void* world, void* building, void* result) {
    const auto caller = caller_rva(_ReturnAddress());
    auto* value = std::bit_cast<MineElectricity>(previousMineElectricity)(world, building, result);
    if (minesReady && caller == mineElectricityCall + 5 && tick.matches(building, mineCall) &&
        tick.framework) {
        // The game has rewritten the power row. Scale all rows once before
        // the stock and free space check at 1CC81A.
        Identity id;
        if (tick.recipe && identify(building, id)) {
            // 1CC5DC reads the first output coefficient before the recipe hook.
            // Match that resource in the committed result for the workday history.
            std::array<Row, rowLimit> rows;
            std::size_t count{};
            const auto* outputs = reinterpret_cast<const List*>(id.definition + outputOffset);
            const auto* measured =
                copy_rows(outputs, rows.data(), count) && count ? rows[0].resource : nullptr;
            tick.factor *= scale_rows(result, *tick.recipe, id.asset, false, measured, electricity_resource(),
                                      tick.electricity);
        } else
            scale_electricity(result, electricity_resource(), tick.electricity);
    }
    return value;
}
using MineTick = void (*)(void*, void*);
void tick_mine(void* world, void* building) {
    tick = {};
    std::bit_cast<MineTick>(previousMineTick)(world, building);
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
    constexpr auto source = N < firstTreatmentRow   ? PanelList::definition
                            : N < firstMaterialsRow ? PanelList::liquid
                                                    : PanelList::materials;
    if (shownBuilding)
        list = shown_list(mbf::production::sources(), shownBuilding, list, electricity_resource(), source);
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
                       calls_to(host, mineElectricityCall, mineElectricityRva) && host.installInlineHook &&
                       host.readablePtr(image + mineWorkday, sizeof(workdayEntry)) &&
                       std::memcmp(image + mineWorkday, workdayEntry, sizeof(workdayEntry)) == 0;
    const bool hooked = (scaling || mines) &&
                        install_chain(&host, recipeRva, recipeEntry, reinterpret_cast<void*>(&scale_recipe),
                                      &previousRecipe, "MBF production scaling");
    scalingReady = scaling && hooked;
    // The detours stay inert until all mine bindings are ready.
    static void* originalWorkday{};
    mbf_mine_resume = host.exeBase + mineWorkday + sizeof(workdayEntry);
    minesReady = mines && hooked &&
                 install_chain(&host, mineElectricityRva, mineElectricityEntry,
                               reinterpret_cast<void*>(&scale_mine_electricity), &previousMineElectricity,
                               "MBF production mine electricity") &&
                 install_chain(&host, mineTickRva, mineTickEntry, reinterpret_cast<void*>(&tick_mine),
                               &previousMineTick, "MBF production mine tick") &&
                 host.installInlineHook(host.exeBase + mineWorkday,
                                        reinterpret_cast<void*>(&mbf_mine_workday), &originalWorkday,
                                        workdayEntry, sizeof(workdayEntry), "MBF mine workday coefficient");
    return (scalingReady ? MBF_PRODUCTION_SCALING : 0U) | (minesReady ? MBF_PRODUCTION_MINES : 0U);
}
bool install_treatment(const TsmHost& host) noexcept {
    return calls_to(host, treatmentCall, treatmentRva) &&
           install_chain(&host, treatmentRva, treatmentEntry, reinterpret_cast<void*>(&scale_treatment),
                         &previousTreatment, "MBF production treatment");
}
struct Patch {
    unsigned site, original;
    const void* callback;
    std::uintptr_t* previous;
    Chain found{};
    Byte* relay{};
    DWORD protection{};
};
bool install_calls(const TsmHost& host, std::span<Patch> patches, const char* label) noexcept {
    if (!host.allocNear)
        return false;
    for (auto& p : patches) {
        if (!chain(host, p.site, p.original, p.found)) {
            host.log("ModularFramework %s: unknown call at %X", label, p.site);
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
        char path[MAX_PATH]{};
        GetModuleFileNameA(module_at(p.found.destination), path, MAX_PATH);
        host.log("ModularFramework %s chain %X %s at %p", label, p.site, path,
                 std::bit_cast<void*>(p.found.destination));
    }
    while (open > 0) {
        --open;
        DWORD ignored{};
        VirtualProtect(host.exeBase + patches[open].site, 5, patches[open].protection, &ignored);
    }
    return all;
}
// Validate the full set before changing any window call.
template <std::size_t... N>
bool install_window_rows(const TsmHost& host, std::index_sequence<N...>) noexcept {
    std::array<Patch, 1 + sizeof...(N)> patches{
        {{windowCall, windowRva, std::bit_cast<const void*>(&draw_window), &previousWindow},
         {rowCalls[N], rowRva, std::bit_cast<const void*>(&draw_row<N>), &previousRow[N]}...}};
    return install_calls(host, patches, "production window");
}
bool install_window(const TsmHost& host) noexcept {
    return install_window_rows(host, std::make_index_sequence<std::size(rowCalls)>{});
}
} // namespace

bool electricity_calls(const TsmHost& host, std::span<const unsigned> sites, const void* const* callbacks,
                       std::uintptr_t* previous) noexcept {
    std::array<Patch, 32> patches{};
    if (sites.empty() || sites.size() > patches.size())
        return false;
    for (size_t i = 0; i < sites.size(); ++i)
        patches[i] = {sites[i], 0x1d6200, callbacks[i], previous + i};
    return install_calls(host, std::span(patches).first(sites.size()), "electricity");
}

void set_fallback(Fallback value, Needed check) noexcept {
    needed.store(check);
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
        tick = {};
        sources.seal();
        Identity id;
        Values values;
        if (has_production(sources) && identify(building, id, true) &&
            resolve(sources, building, id, MBF_PRODUCTION_TICK, values) &&
            std::isfinite(amount * static_cast<float>(values.amount))) {
            tick = {building,
                    static_cast<float>(values.amount),
                    static_cast<float>(values.electricity),
                    values.framework,
                    values.recipe,
                    caller};
            if (tick.recipe)
                std::memcpy(recipeAsset.data(), id.asset, recipeAsset.size());
        }
        if (electricity)
            *electricity = correction(tick, caller);
        return amount * tick.factor;
    }
    if (caller != shortfallCall + 5 || !tick.matches(building, tickCall))
        return amount;
    const auto last = tick;
    tick = {};
    if (electricity)
        *electricity = correction(last, caller);
    return amount * last.factor;
}

namespace {
bool resource_factor(const RecipeEffects& effects, const BuildingFacts* design, const void* resource,
                     bool input, bool treatment, double& factor) noexcept {
    __try {
        if (!resource)
            return false;
        const auto* name = static_cast<const char*>(resource);
        const auto len = strnlen(name, 32);
        if (!len || len == 32)
            return false;
        const std::string_view id{name, len};
        // Treatment couples water quality to both output quantities and
        // the usagewater balance. Change only independent input rows.
        if (treatment && (!input || id == "water" || id == "usagewater")) {
            factor = 1.;
            return true;
        }
        factor = effects.factor(design, id, input);
        return usable(factor);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
float scale_rows(void* result, const RecipeEffects& effects, const char* asset, bool treatment,
                 const void* measured, const void* power, float ratio) noexcept {
    if (!result)
        return 1.F;
    const bool correctPower = power && ratio != 1.F && ratio >= 0 && std::isfinite(ratio);
    bool writing = false;
    __try {
        auto* bytes = static_cast<Byte*>(result);
        Byte *first{}, *last{};
        std::memcpy(&first, bytes + resultFirst, sizeof(first));
        std::memcpy(&last, bytes + resultLast, sizeof(last));
        const auto begin = reinterpret_cast<std::uintptr_t>(first);
        const auto end = reinterpret_cast<std::uintptr_t>(last);
        if (!begin || end < begin || (end - begin) % entryStride || (end - begin) / entryStride > entryLimit)
            return 1.F;
        const auto count = (end - begin) / entryStride;
        std::array<float, entryLimit> changed{};
        float outputRatio = 1.F;
        // The design applies to every row. Do not retain it after this result.
        const auto* design = asset ? building_facts(asset) : nullptr;
        for (std::size_t n = 0; n < count; ++n) {
            const auto* entry = first + n * entryStride;
            const void* resource{};
            float value{};
            std::memcpy(&resource, entry + entryResource, sizeof(resource));
            std::memcpy(&value, entry, sizeof(value));
            double factor{};
            if (!asset || !std::isfinite(value) ||
                !resource_factor(effects, design, resource, value < 0, treatment, factor) ||
                !usable(std::abs(value * factor))) {
                // Power correction is independent of invalid resource coefficients.
                if (correctPower)
                    scale_electricity(result, power, ratio);
                return 1.F;
            }
            if (measured && resource == measured && value > 0)
                outputRatio = static_cast<float>(factor);
            changed[n] = static_cast<float>(value * factor);
            // Preserve the two rounding steps. Positive electricity rows are outputs.
            if (correctPower && resource == power && changed[n] < 0) {
                const auto adjusted = changed[n] * ratio;
                if (std::isfinite(adjusted))
                    changed[n] = adjusted;
            }
        }
        writing = true;
        for (std::size_t n = 0; n < count; ++n)
            std::memcpy(first + n * entryStride, &changed[n], sizeof(float));
        return outputRatio;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (!writing && correctPower)
            scale_electricity(result, power, ratio);
        return 1.F;
    }
}

} // namespace
void scale_resources(void* result, const RecipeEffects& effects, const char* asset, const void* electricity,
                     float ratio) noexcept {
    scale_rows(result, effects, asset, false, nullptr, electricity, ratio);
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

extern "C" float mbf_mine_coefficient(const void* building, float base, float work) noexcept {
    if (!minesReady || !building || !tick.matches(building, mineCall) || tick.factor == 1.F || !(base > 0))
        return base;
    const float adjusted = base * tick.factor;
    if (adjusted == 0 && tick.factor == 0)
        return 0;
    return adjusted > 0 && std::isfinite(adjusted) && std::isfinite(work * adjusted) ? adjusted : base;
}
const List* shown_list(Sources& sources, const void* building, const List* list, const void* electricity,
                       PanelList source) noexcept {
    const bool treatmentInput = source != PanelList::definition;
    sources.seal();
    Identity id;
    if (!list || !has_production(sources) || !identify(building, id, true))
        return list;
    if (treatmentInput && id.type != 0x61 && id.type != 0x62)
        return list;
    const bool input = treatmentInput || reinterpret_cast<const Byte*>(list) == id.definition + inputOffset;
    const bool output = reinterpret_cast<const Byte*>(list) == id.definition + outputOffset;
    Values values;
    std::size_t count{};
    std::array<Row, rowLimit> rows;
    if (input == output || !resolve(sources, building, id, MBF_PRODUCTION_DISPLAY, values) ||
        !copy_rows(list, rows.data(), count))
        return list;
    if (treatmentInput) {
        // Only accept rows copied by the game from this plant's inputs.
        std::array<Row, rowLimit> inputs;
        std::size_t size{};
        if (!count ||
            !copy_rows(reinterpret_cast<const List*>(id.definition + inputOffset), inputs.data(), size) ||
            count > size)
            return list;
        std::size_t next{};
        for (std::size_t i = 0; i < count; ++i) {
            const auto& row = rows[i];
            while (next < size &&
                   (inputs[next].resource != row.resource || inputs[next].amount != row.amount))
                ++next;
            if (next == size)
                return list;
            ++next;
        }
    }
    const auto ratio = static_cast<float>(input ? values.shownInput : values.shownOutput);
    const auto* design = values.recipe ? building_facts(id.asset) : nullptr;
    for (std::size_t i = 0; i < count; ++i) {
        const bool power = input && values.framework && electricity && rows[i].resource == electricity;
        rows[i].amount *= power ? static_cast<float>(values.electricity) : ratio;
        if (values.recipe) {
            double factor{};
            if (!resource_factor(*values.recipe, design, rows[i].resource, input, values.treatment, factor))
                return list;
            rows[i].amount *= static_cast<float>(factor);
        }
        if (!std::isfinite(rows[i].amount))
            return list;
    }
    // The panel keeps row pointers for one frame. Publish only validated rows.
    struct DisplayCopy {
        std::array<Row, rowLimit> rows;
        List list;
    };
    thread_local DisplayCopy inputCopy, outputCopy, liquid, materials;
    auto& copy = source == PanelList::liquid      ? liquid
                 : source == PanelList::materials ? materials
                 : output                         ? outputCopy
                                                  : inputCopy;
    auto* first = copy.rows.data();
    std::copy_n(rows.data(), count, first);
    copy.list = {first, first + count, first + count};
    return &copy.list;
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
    report(Route::recipe, (features & MBF_PRODUCTION_SCALING) != 0);
    report(Route::mines, (features & MBF_PRODUCTION_MINES) != 0);
    report(Route::treatment, (features & MBF_PRODUCTION_TREATMENT) != 0);
    report(Route::production_ui, (features & MBF_PRODUCTION_SHOWN) != 0);
    host.log("ModularFramework production features=%u", features);
    return features;
}
} // namespace mbf::native::production
