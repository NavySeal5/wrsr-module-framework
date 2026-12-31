#include "native_hook.hpp"
#include "waste_bins.hpp"
#include <atomic>
#include <intrin.h>

#include "native_status.hpp"

namespace mbf::native {
namespace {
using namespace waste;
using Byte = unsigned char;
using Deposit = void (*)(Address, Address, Address, float);
using Production = void (*)(Address, Address, float, Address);
const TsmHost* loader{};
void* previous{};
void* previousProduction{};
unsigned selected{};
using Counter = std::atomic<unsigned long long>;
struct Counts {
    Counter calls{}, wrongWorld{}, unreadable{}, otherSource{}, matched{};
    unsigned begin(const char* path, Address caller, Address world, Address building);
};
Counts deposits{}, production{};
constexpr unsigned limit = 64;

unsigned Counts::begin(const char* path, Address caller, Address world, Address building) {
    const auto call = ++calls;
    unsigned id{};
    Counter* outcome = &matched;
    const char* reason = "selected";
    if (world != reinterpret_cast<Address>(loader->exeBase) + worldRva) {
        outcome = &wrongWorld;
        reason = "world";
    } else if (!copy_at(building, 0, id)) {
        outcome = &unreadable;
        reason = "unreadable";
    } else if (id != selected) {
        outcome = &otherSource;
        reason = "other";
    }
    const auto ordinal = ++(*outcome);
    const bool trace = outcome == &matched && ordinal <= limit;
    // Sample the log, never the counts. Keep reporting after the detailed trace ends.
    if (trace || ordinal <= 4 || std::has_single_bit(ordinal) || std::has_single_bit(call)) {
        const auto offset = caller - reinterpret_cast<Address>(loader->exeBase);
        loader->log("ModularFramework waste calls=%llu worldMismatch=%llu unreadable=%llu other=%llu "
                    "matched=%llu result=%s source=%d returnRva=%llX path=%s",
                    call, wrongWorld.load(), unreadable.load(), otherSource.load(), matched.load(), reason,
                    outcome == &wrongWorld || outcome == &unreadable ? -1 : static_cast<int>(id),
                    offset < loader->exeSize ? static_cast<unsigned long long>(offset) : 0ULL, path);
    }
    return trace ? static_cast<unsigned>(ordinal) : 0;
}

// Production appends transfer records to a work list. It can leave the bin unchanged until later.
void observe_production(Address world, Address building, float factor, Address work) {
    const auto event =
        production.begin("production", reinterpret_cast<Address>(_ReturnAddress()), world, building);
    constexpr size_t stride = 0x38;
    Range before{}, after{};
    const bool captured = event && copy_at(work, 0x38, before) && before.valid(stride, 4096);
    reinterpret_cast<Production>(previousProduction)(world, building, factor, work);
    if (!event)
        return;
    Table reference{};
    if (!captured || !copy_at(work, 0x38, after) || !after.valid(stride, 4096) ||
        after.last - after.first < before.last - before.first || !reference_table(world, reference)) {
        loader->log("ModularFramework waste production=%u source=%u invalid list or template", event,
                    selected);
        return;
    }
    // The append can reallocate the list. Only use the old byte count.
    const auto first = after.first + (before.last - before.first);
    const auto count = (after.last - first) / stride;
    loader->log("ModularFramework waste production=%u source=%u factor=%.9g appended=%zu", event, selected,
                factor, count);
    if (count > 32)
        return;
    for (size_t i = 0; i < count; ++i) {
        const auto record = first + i * stride;
        Address target{};
        unsigned id{};
        Mass mass{};
        if (!copy_at(record, 0x20, target) || !copy_at(target, 0, id) ||
            !composition(record + 8, reference, mass)) {
            loader->log("ModularFramework waste production=%u record=%zu invalid destination or composition",
                        event, i);
            continue;
        }
        for (size_t j = 0; j < mass.size(); ++j)
            if (mass[j] != 0)
                loader->log("ModularFramework waste production=%u record=%zu destination=%u %s queued=%.9g",
                            event, i, id, names[j], mass[j]);
    }
}

bool capture(Sample& sample, Address building, const Table& reference) {
    Range stands{};
    if (!sample.collect(building, reference) || !copy_at(building, 0x1140, stands) || !stands.valid(8, 16))
        return false;
    for (auto at = stands.first; at < stands.last; at += 8) {
        Address stand{};
        if (!copy_at(at, 0, stand) || !sample.collect(stand, reference))
            return false;
    }
    return true;
}

void observe(Address world, Address building, Address input, float factor) {
    // Keep the game caller visible to the direct waste hook during this probe.
    struct RestoreCaller {
        Address previous;
        ~RestoreCaller() {
            observedCaller = previous;
        }
    } restore{observedCaller};
    observedCaller = reinterpret_cast<Address>(_ReturnAddress());
    const auto event =
        deposits.begin("deposit", reinterpret_cast<Address>(_ReturnAddress()), world, building);
    const auto next = reinterpret_cast<Deposit>(previous);
    if (!event) {
        next(world, building, input, factor);
        return;
    }
    Table reference{};
    Mass incoming{};
    Sample before{}, after{};
    const bool known = reference_table(world, reference);
    const bool validInput = known && composition(input, reference, incoming);
    const bool captured = known && capture(before, building, reference);
    // The game can free the composition here. Forward the original arguments exactly once.
    next(world, building, input, factor);
    bool valid = captured && capture(after, building, reference) && before.count == after.count;
    for (size_t i = 0; valid && i < before.count; ++i) {
        const auto& a = before.bins[i];
        const auto& b = after.bins[i];
        valid = a.id == b.id && a.index == b.index && a.kind == b.kind && a.capacity == b.capacity;
    }
    loader->log(
        "ModularFramework waste event=%u source=%u factor=%.9g template=%d input=%d bins=%d count=%zu", event,
        selected, factor, static_cast<int>(known), static_cast<int>(validInput), static_cast<int>(valid),
        before.count);
    if (validInput) {
        for (size_t j = 0; j < incoming.size(); ++j)
            if (incoming[j] != 0)
                loader->log("ModularFramework waste event=%u input %s=%.9g", event, names[j], incoming[j]);
    }
    unsigned changes{};
    for (size_t i = 0; valid && i < before.count; ++i) {
        const auto& a = before.bins[i];
        const auto& b = after.bins[i];
        for (size_t j = 0; j < a.mass.size(); ++j) {
            if (a.mass[j] == b.mass[j])
                continue;
            ++changes;
            loader->log("ModularFramework waste event=%u destination=%u slot=%u kind=%u capacity=%.9g %s "
                        "before=%.9g after=%.9g delta=%.9g",
                        event, a.id, a.index, a.kind, a.capacity, names[j], a.mass[j], b.mass[j],
                        b.mass[j] - a.mass[j]);
        }
    }
    if (valid && !changes)
        loader->log("ModularFramework waste event=%u no observed change", event);
    if (event == limit)
        loader->log("ModularFramework waste trace limit reached");
}
} // namespace

void start_waste_probe(const TsmHost& host, int building) noexcept {
    constexpr Byte addition[]{0xf3, 0x41, 0x0f, 0x10, 0x44, 0xcd, 0x08, 0xf3, 0x41, 0x0f, 0x58,
                              0x44, 0xca, 0x08, 0xf3, 0x41, 0x0f, 0x11, 0x44, 0xca, 0x08};
    if (building < 0 || previous || previousProduction)
        return;
    loader = &host;
    selected = static_cast<unsigned>(building);
    if (!host.exeBase || host.exeSize < worldRva + 0x12140) {
        report(Route::deposit_probe, false);
        report(Route::production_probe, false);
        host.log("ModularFramework waste probe disabled: invalid executable");
        return;
    }
    if (std::memcmp(host.exeBase + 0x1b2826, addition, sizeof(addition)) != 0 ||
        !install_chain(&host, depositRva, depositEntry, reinterpret_cast<void*>(&observe), &previous,
                       "MBF waste")) {
        report(Route::deposit_probe, false);
        host.log("ModularFramework waste deposit disabled: unknown binding or hook failure");
    } else {
        host.log("ModularFramework waste probe ready building=%u limit=%u counters=all", selected, limit);
    }
    constexpr Byte productionEntry[]{0x48, 0x8b, 0xc4, 0x4c, 0x89, 0x48, 0x20, 0x55,
                                     0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56};
    constexpr Byte scale[]{0x0f, 0x28, 0xc6, 0xf3, 0x41, 0x0f, 0x59, 0x44,
                           0xca, 0x08, 0xf3, 0x0f, 0x11, 0x44, 0x24, 0x38};
    constexpr Byte append[]{0xe8, 0x20, 0xfe, 0x06, 0x00};
    if (std::memcmp(host.exeBase + 0x1a99f2, scale, sizeof(scale)) != 0 ||
        std::memcmp(host.exeBase + 0x1aa3cb, append, sizeof(append)) != 0 ||
        !install_chain(&host, 0x1a9820, productionEntry, reinterpret_cast<void*>(&observe_production),
                       &previousProduction, "MBF waste production")) {
        report(Route::production_probe, false);
        host.log("ModularFramework waste production disabled: unknown binding or hook failure");
        return;
    }
    host.log("ModularFramework waste production ready building=%u limit=%u counters=all", selected, limit);
}
} // namespace mbf::native
