#include "grid.hpp"
#include "native_hook.hpp"
#include <array>
#include <atomic>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cwchar>
#include <intrin.h>
#include <set>
#include <string>

namespace mbf::native {
uintptr_t removal_building(const grid::Site&, uint32_t, std::string_view);
namespace {
using Address = std::uintptr_t;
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
constexpr unsigned worldRva = 0xa1ef20;
constexpr unsigned entryRva = 0x1b1d80;

// Copy only while the native call owns the records. Never retain a game object.
template <class T> bool copy_at(Address base, size_t offset, T& out) noexcept {
    SIZE_T size{};
    return base && base <= UINTPTR_MAX - offset &&
           ReadProcessMemory(GetCurrentProcess(), std::bit_cast<LPCVOID>(base + offset), &out, sizeof(out),
                             &size) &&
           size == sizeof(out);
}
struct Range {
    Address first, last;
    bool valid(size_t stride, size_t maximum) const {
        return last >= first && (first || !last) && (last - first) % stride == 0 &&
               (last - first) / stride <= maximum;
    }
};
struct Entry {
    Address resource;
    float tonnes;
    unsigned reserved;
};
static_assert(sizeof(Entry) == 16);
using Table = std::array<Entry, 10>;
using Mass = std::array<float, 10>;
constexpr const char* names[]{"waste_gravel", "waste_steel", "waste_aluminium", "waste_plastic",
                              "waste_bio",    "fertiliser",  "waste_burnable",  "waste_toxic",
                              "waste_other",  "waste_ash"};

bool table(Address base, size_t offset, Table& out) {
    Range range{};
    return copy_at(base, offset, range) && range.valid(sizeof(Entry), out.size()) &&
           range.last - range.first == sizeof(out) && copy_at(range.first, 0, out);
}
bool composition(Address address, const Table& reference, Mass& mass) {
    Table entries{};
    if (!table(address, 0, entries))
        return false;
    for (size_t i = 0; i < entries.size(); ++i) {
        if (entries[i].resource != reference[i].resource || !std::isfinite(entries[i].tonnes))
            return false;
        mass[i] = entries[i].tonnes;
    }
    return true;
}
struct Bin {
    Address storage;
    unsigned id, index, kind;
    float capacity;
    Mass mass;
};
struct Sample {
    std::array<Bin, 32> bins{};
    size_t count{};
    bool collect(Address object, const Table& reference) {
        Range stores{};
        unsigned id{};
        if (!copy_at(object, 0, id) || !copy_at(object, 0x970, stores) || !stores.valid(0xe0, 64))
            return false;
        for (auto at = stores.first; at < stores.last; at += 0xe0) {
            struct Metadata {
                unsigned kind;
                float capacity;
                unsigned type;
            } meta{};
            if (!copy_at(at, 0x88, meta))
                return false;
            if (meta.type != 17 || (meta.kind != 5 && meta.kind != 6))
                continue;
            if (count == bins.size() || !std::isfinite(meta.capacity) || meta.capacity < 0)
                return false;
            auto& bin = bins[count++];
            bin.storage = at;
            bin.id = id;
            bin.index = static_cast<unsigned>((at - stores.first) / 0xe0);
            bin.kind = meta.kind;
            bin.capacity = meta.capacity;
            if (!composition(at, reference, bin.mass))
                return false;
        }
        return true;
    }
    bool capture(Address building, const Table& reference) {
        Range stands{};
        if (!collect(building, reference) || !copy_at(building, 0x1140, stands) || !stands.valid(8, 16))
            return false;
        for (auto at = stands.first; at < stands.last; at += 8) {
            Address stand{};
            if (!copy_at(at, 0, stand) || !collect(stand, reference))
                return false;
        }
        return true;
    }
};
bool reference_table(Address world, Table& reference) {
    if (!table(world, 0x12130, reference))
        return false;
    for (size_t i = 0; i < reference.size(); ++i) {
        char label[24]{};
        if (!copy_at(reference[i].resource, 0, label) || std::strncmp(label, names[i], sizeof(label)) != 0)
            return false;
    }
    return true;
}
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

void observe(Address world, Address building, Address input, float factor) {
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
    const bool captured = known && before.capture(building, reference);
    // The game can free the composition here. Forward the original arguments exactly once.
    next(world, building, input, factor);
    bool valid = captured && after.capture(building, reference) && before.count == after.count;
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

using AddWaste = bool (*)(Address, Address, Address, unsigned char);
namespace {
bool parse_recipe(std::string_view recipe, Table& input) {
    if (recipe.size() >= 511)
        return false;
    for (auto& entry : input)
        entry.tonnes = 0;
    for (;;) {
        const auto comma = recipe.find(',');
        const auto item = recipe.substr(0, comma);
        const auto split = item.find(':');
        if (split == std::string_view::npos)
            return false;
        size_t index{};
        while (index < input.size() && item.substr(0, split) != names[index])
            ++index;
        if (index == input.size() || input[index].tonnes != 0)
            return false;
        auto& value = input[index].tonnes;
        const auto end = item.data() + item.size();
        const auto parsed = std::from_chars(item.data() + split + 1, end, value);
        if (parsed.ec != std::errc{} || parsed.ptr != end || !std::isnormal(value) || value <= 0)
            return false;
        if (comma == std::string_view::npos)
            break;
        recipe.remove_prefix(comma + 1);
    }
    return true;
}
constexpr char standard[] = "waste_other:0.100";
std::array<char, 512> defaultRecipe{};
bool has_config(const TsmHost& host) {
    return host.structSize >= offsetof(TsmHost, configString) + sizeof(host.configString) &&
           host.configString;
}
void read_recipe(const TsmHost& host, const char* key, const char* fallback, std::array<char, 512>& value) {
    std::memcpy(value.data(), fallback, std::strlen(fallback) + 1);
    if (has_config(host)) {
        host.configString("plugins\\ModularFramework.ini", "ModuleRemovalWaste", key, value.data(),
                          static_cast<int>(value.size()), fallback);
        value.back() = 0;
    }
}
} // namespace
namespace {
// 'commit' false only checks that the bin takes the waste.
bool fill_bin(Address world, Address building, std::string_view recipe, AddWaste add, bool commit) {
    Table input{};
    Sample local{};
    if (!add || !reference_table(world, input) || !local.collect(building, input) || local.count != 1)
        return false;
    const auto& bin = local.bins[0];
    if (!parse_recipe(recipe, input))
        return false;
    double total{};
    for (size_t i = 0; i < input.size(); ++i) {
        const float before = bin.mass[i], after = before + input[i].tonnes;
        if (before < 0 || (input[i].tonnes > 0 && after <= before))
            return false;
        total += after;
    }
    Sample current{};
    if (total > bin.capacity || !current.collect(building, input) || current.count != 1 ||
        current.bins[0].storage != bin.storage || current.bins[0].capacity != bin.capacity ||
        current.bins[0].mass != bin.mass)
        return false;
    if (!commit)
        return true;
    // The native helper borrows both ranges. It returns false before any store.
    const auto end = input.data() + input.size();
    struct Buffer {
        Entry *first, *last, *limit;
    } buffer{input.data(), end, end};
    return add(world, bin.storage, reinterpret_cast<Address>(&buffer), 1);
}
} // namespace
bool add_removal(Address world, Address building, std::string_view recipe, AddWaste add) {
    return fill_bin(world, building, recipe, add, true);
}
namespace {
const TsmHost* removalHost{};
void prepare_removal(grid::Part& part) {
    std::array<char, 512> value{};
    read_recipe(*removalHost, part.id.c_str(), defaultRecipe.data(), value);
    part.removalWaste = value.data();
    Table test{};
    if (!parse_recipe(part.removalWaste, test))
        removalHost->log(
            "ModularFramework invalid removal waste module=%s. Removal blocked when waste is on.",
            part.id.c_str());
}
enum class Mode { unknown, off, on };
Mode waste_mode() {
    int mode{};
    if (!removalHost || !removalHost->exeBase || removalHost->exeSize < worldRva + 0x12140 ||
        !copy_at(reinterpret_cast<Address>(removalHost->exeBase) + worldRva, 0x5e0, mode))
        return Mode::unknown;
    return mode > 0 ? Mode::on : Mode::off;
}
// A completed order tries again each service step. Log one denial for each module until a success.
std::set<std::string, std::less<>> denied;
bool dispose(const grid::Site& site, uint32_t type, std::string_view anchor, const grid::Part& part,
             bool commit) noexcept {
    const auto& host = *removalHost;
    const auto& id = part.id;
    const auto& text = part.removalWaste;
    try {
        const auto mode = waste_mode();
        if (mode == Mode::off) {
            if (commit)
                host.log("ModularFramework removal without waste module=%s management=off", id.c_str());
            return true;
        }
        if (mode == Mode::unknown) {
            host.log("ModularFramework removal denied. Cannot read waste management setting.");
            return false;
        }
        const auto world = reinterpret_cast<Address>(host.exeBase) + worldRva;
        constexpr Byte entry[]{0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24,
                               0x10, 0x48, 0x89, 0x7c, 0x24, 0x18, 0x49, 0x8b, 0xf8};
        constexpr Byte loop[]{0x45, 0x84, 0xc9, 0x74, 0x17, 0xf3, 0x41, 0x0f, 0x10, 0x44, 0xc8, 0x08, 0xf3,
                              0x41, 0x0f, 0x58, 0x44, 0xca, 0x08, 0xf3, 0x41, 0x0f, 0x11, 0x44, 0xca, 0x08};
        auto* fn = host.exeBase + 0x4458a0;
        if (!std::memcmp(fn, entry, sizeof(entry)) &&
            !std::memcmp(host.exeBase + 0x445945, loop, sizeof(loop)) &&
            fill_bin(world, removal_building(site, type, anchor), text, reinterpret_cast<AddWaste>(fn),
                     commit)) {
            if (commit) {
                denied.erase(id);
                host.log("ModularFramework removal waste added module=%s tonnes=%s", id.c_str(),
                         text.c_str());
            }
            return true;
        }
    } catch (...) {
    }
    try {
        if (!denied.insert(id).second)
            return false;
    } catch (...) {
    }
    host.log(
        "ModularFramework removal denied module=%s. Check waste recipe, building, binding and bin space.",
        id.c_str());
    return false;
}
bool remove_module(const grid::Site& site, uint32_t type, std::string_view anchor,
                   const grid::Part& part) noexcept {
    return dispose(site, type, anchor, part, true);
}
bool check_module(const grid::Site& site, uint32_t type, std::string_view anchor,
                  const grid::Part& part) noexcept {
    return dispose(site, type, anchor, part, false);
}
} // namespace
void configure_removal(const TsmHost& host) noexcept {
    read_recipe(host, "Default", standard, defaultRecipe);
    Table test{};
    if (!parse_recipe(defaultRecipe.data(), test)) {
        host.log("ModularFramework invalid default removal waste. Using %s", standard);
        std::memcpy(defaultRecipe.data(), standard, sizeof(standard));
    }
    host.log("ModularFramework default removal waste=%s", defaultRecipe.data());
}
std::wstring removal_label(const grid::Part& part) {
    const auto mode = waste_mode();
    if (mode == Mode::off)
        return L"No waste. Management off.";
    if (mode == Mode::unknown)
        return L"Waste setting unavailable.";
    Table input{};
    if (!parse_recipe(part.removalWaste, input))
        return L"Invalid waste recipe.";
    double total{};
    for (const auto& item : input)
        total += item.tonnes;
    wchar_t label[64]{};
    std::swprintf(label, 64, L"Mixed waste  %.6g t", total);
    return label;
}
void start_removal(const TsmHost& host) {
    removalHost = &host;
    grid::set_deposit(remove_module, prepare_removal, check_module,
                      []() noexcept { return waste_mode() == Mode::off; });
}
void start_waste_probe(const TsmHost& host, int building) noexcept {
    constexpr Byte entry[]{0x48, 0x8b, 0xc4, 0x4c, 0x89, 0x40, 0x18, 0x48,
                           0x89, 0x50, 0x10, 0x55, 0x56, 0x57, 0x41, 0x54};
    constexpr Byte addition[]{0xf3, 0x41, 0x0f, 0x10, 0x44, 0xcd, 0x08, 0xf3, 0x41, 0x0f, 0x58,
                              0x44, 0xca, 0x08, 0xf3, 0x41, 0x0f, 0x11, 0x44, 0xca, 0x08};
    if (building < 0 || previous || previousProduction)
        return;
    loader = &host;
    selected = static_cast<unsigned>(building);
    if (!host.exeBase || host.exeSize < worldRva + 0x12140) {
        host.log("ModularFramework waste probe disabled: invalid executable");
        return;
    }
    if (std::memcmp(host.exeBase + 0x1b2826, addition, sizeof(addition)) != 0 ||
        !install_chain(&host, entryRva, entry, reinterpret_cast<void*>(&observe), &previous, "MBF waste")) {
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
        host.log("ModularFramework waste production disabled: unknown binding or hook failure");
        return;
    }
    host.log("ModularFramework waste production ready building=%u limit=%u counters=all", selected, limit);
}
} // namespace mbf::native
