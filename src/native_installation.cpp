#include "connection_orders.hpp"
#include "installation_bill.hpp"
#include "inventory_events.hpp"
#include "maintenance_turn.hpp"
#include "native_effects.hpp"
#include "native_hook.hpp"
#include "native_priority.hpp"
#include "native_section.hpp"
#include "native_transformer.hpp"
#include "resource_requests.hpp"
#include <algorithm>
#include <bit>
#include <charconv>
#include <intrin.h>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <unordered_map>

#include "native_status.hpp"

namespace mbf::native {

Byte* tracked_building(std::string_view);
std::optional<grid::Site> tracked_site(const Byte*);
std::string building_anchor(const Byte*, std::string_view, uint32_t);
namespace {
using namespace installation;
using Address = uintptr_t;
using Start = void (*)(Byte*, Byte*, Byte, Byte);
using Build = int (*)(Byte*, Byte*, Byte, Byte*);
using Classify = Byte (*)(Byte*, Byte*);
using Repair = void (*)(Byte*, Byte*);
using Lookup = Address (*)(Byte*, const char*);
using Grow = void (*)(Byte*, size_t);
const TsmHost* host{};
void *previousBuild{}, *previousRepair{}, *previousClassify{}, *previousRelease{}, *previousIncrease{};
bool ready{};
// ModuleConstruction is on.
bool requested{};
// The native priority bindings are correct.
bool nativePriority{};
bool categorySearch{};
void* previousAssignment{};
unsigned service_days(const char* category) {
    constexpr auto ini = "plugins\\ModularFramework.ini";
    if (!host->configString)
        return 3650;
    char fallback[32]{}, value[32]{};
    host->configString(ini, "ModuleMaintenance", "Default", fallback, sizeof(fallback), "3650");
    host->configString(ini, "ModuleMaintenance", category, value, sizeof(value), fallback);
    unsigned days{};
    const auto end = value + strnlen(value, sizeof(value));
    const auto result = std::from_chars(value, end, days);
    if (result.ec != std::errc{} || result.ptr != end || days > 365000) {
        host->log("MBF invalid maintenance lifetime %s. Using 3650 days", category);
        return 3650;
    }
    host->log("MBF maintenance %s lifetime=%u days", category, days);
    return days;
}
// The machine wear function is verified. This also applies without module construction.
bool machineWearKnown{};
// The question to Construction Resources. Null if it is not installed or is off.
int (*delivery)(const char*){};
// Buildings that already have a repair cost error in the log.
std::set<const Byte*> repairFailures;
constexpr Byte builder[]{0x40, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56,
                         0x41, 0x57, 0x48, 0x8d, 0xac, 0x24, 0x60, 0xde, 0xff, 0xff};
constexpr Byte lookup[]{0x40, 0x55, 0x57, 0x41, 0x56, 0x48, 0x8b, 0xec, 0x48, 0x83, 0xec, 0x40};
constexpr Byte grow[]{0x48, 0x83, 0xec, 0x28, 0x4c, 0x8b, 0x51, 0x10};
constexpr Byte buildCall[]{0xe8, 0x2f, 0xef, 0xff, 0xff};
template <size_t N> bool matches(size_t rva, const Byte (&bytes)[N]) {
    return std::memcmp(host->exeBase + rva, bytes, N) == 0;
}
std::string read_recipe(const char* id) {
    constexpr const char* ini = "plugins\\ModularFramework.ini";
    if (!host || !host->configString)
        return std::string(grid::defaultRecipe);
    char fallback[512]{}, value[512]{};
    host->configString(ini, "ModuleInstallation", "Default", fallback, sizeof(fallback),
                       grid::defaultRecipe.data());
    host->configString(ini, "ModuleInstallation", id, value, sizeof(value),
                       grid::has_recipe_default(id) ? "" : fallback);
    return std::string(value, strnlen(value, sizeof(value)));
}
Byte* world() {
    return host->exeBase + 0xa1ef20;
}
template <class T> T get(const Byte* base, size_t off) {
    if (!base || !host->readablePtr(base + off, sizeof(T)))
        throw std::runtime_error("unreadable installation field");
    T out{};
    std::memcpy(&out, base + off, sizeof(T));
    return out;
}
struct Range {
    Address first, end, capacity;
    bool valid(size_t stride) const {
        return first <= end && end <= capacity && (first || !capacity) && (end - first) % stride == 0 &&
               (capacity - first) % stride == 0 && (capacity - first) / stride <= 65536;
    }
};
Byte* firstJob(Byte* b) {
    auto range = get<Range>(b, 0x610);
    if (!range.valid(0x21b8) || range.end - range.first != 0x21b8)
        return nullptr;
    auto* job = std::bit_cast<Byte*>(range.first);
    return get<unsigned>(job, 4) == 18 ? job : nullptr;
}
bool named(Address resource, const std::string& name) {
    if (!resource)
        return false;
    auto bytes = get<std::array<char, 32>>(std::bit_cast<Byte*>(resource), 0);
    return name.size() < bytes.size() && std::memcmp(bytes.data(), name.c_str(), name.size() + 1) == 0;
}
// The answer for one non-native material. The core keeps it until the next world.
std::optional<resources::Supply> check_material(const std::string& name) noexcept {
    try {
        // The work resource is set with the resource list of a world.
        if (!get<Address>(world(), 0xc368))
            return std::nullopt;
        if (!named(reinterpret_cast<Lookup>(host->exeBase + 0x2c6380)(world(), name.c_str()), name))
            return resources::Supply::unknown;
        return delivery && delivery(name.c_str()) ? resources::Supply::delivered
                                                  : resources::Supply::undelivered;
    } catch (...) {
        return std::nullopt;
    }
}
Byte* resolve(const grid::Installation& t) {
    auto* b = tracked_building(t.anchor);
    if (!b)
        return nullptr;
    auto* def = get<Byte*>(b, 0x318);
    auto asset = get<std::array<char, 64>>(def, 0);
    if (t.site.asset != std::string_view(asset.data(), strnlen(asset.data(), asset.size())) ||
        get<unsigned>(def, 0x368) != t.type || building_anchor(b, t.site.asset, t.type) != t.anchor)
        return nullptr;
    return b;
}
struct Observation {
    std::array<Item, grid::maxMaterials + 1> items{};
    size_t count{};
    Address stage{};
    std::span<const Item> bill() const {
        return std::span(items).first(count);
    }
    JobKey key(Byte* b, const grid::Installation& ticket) const {
        return {std::bit_cast<Address>(b), stage, ticket.generation};
    }
};
Status status(Byte* b, const grid::Recipe& recipe, Observation& observed) {
    auto* job = firstJob(b);
    if (!job)
        return Status::other;
    auto range = get<Range>(job, 8);
    auto count = recipe.materials.size() + 1;
    if (!range.valid(sizeof(Item)) || range.end - range.first != count * sizeof(Item) ||
        count > grid::maxMaterials + 1)
        return Status::other;
    observed.stage = std::bit_cast<Address>(job);
    observed.count = count;
    for (size_t i = 0; i < count; ++i)
        observed.items[i] = get<Item>(std::bit_cast<Byte*>(range.first), i * sizeof(Item));
    return inspect(observed.bill(), get<Address>(world(), 0xc368), recipe, named);
}
Status status(Byte* b, const grid::Recipe& recipe) {
    Observation observed;
    return status(b, recipe, observed);
}
// The game owns both vectors. Replace the bill only inside our synchronous start,
// before vanilla calculates the worker limit or searches for construction offices.
struct Request {
    Byte* building;
    Bill bill;
#ifdef MBF_DEVELOPER_PROBES
    bool trace{};
#endif
    bool applied{};
    bool category{};
};
thread_local Request* request{};
// Category service uses machine replacement search. Installation keeps class 6.
Byte classify(Byte* result, Byte* b) {
    const bool match =
        request && request->applied && request->building == b && _ReturnAddress() == host->exeBase + 0x1c209b;
    const auto value = reinterpret_cast<Classify>(previousClassify)(result, b);
    if (match && result) {
        unsigned kind{};
        std::memcpy(&kind, result, sizeof(kind));
        if (kind == 6) {
            const auto search = priority::order_search(request->category);
            std::memcpy(result, &search.kind, sizeof(search.kind));
            std::memcpy(result + 4, &search.score, sizeof(search.score));
#ifdef MBF_DEVELOPER_PROBES
            if (request->trace)
                host->log("MBF installation requested office search class=%u score=%g", search.kind,
                          search.score);
#endif
        }
    }
    return value;
}
// The game owns the vector. The end pointer changes last.
void write_bill(Byte* job, std::span<const Item> bill) {
    auto range = get<Range>(job, 8);
    if (!range.valid(sizeof(Item)))
        throw std::runtime_error("invalid bill");
    const auto bytes = bill.size_bytes();
    if (range.capacity - range.first < bytes) {
        reinterpret_cast<Grow>(host->exeBase + 0xc9690)(job + 8, bill.size());
        range = get<Range>(job, 8);
    }
    auto* data = std::bit_cast<Byte*>(range.first);
    if (!range.valid(sizeof(Item)) || range.capacity - range.first < bytes || !host->readablePtr(data, bytes))
        throw std::runtime_error("bill allocation failed");
    std::memcpy(data, bill.data(), bytes);
    const auto end = range.first + bytes;
    std::memcpy(job + 16, &end, sizeof(end));
}
#ifdef MBF_DEVELOPER_PROBES
// Log the callers of a native restart. The game caller is not known.
void log_restart_callers() noexcept {
    static unsigned events{};
    if (events >= 20)
        return;
    ++events;
    void* frames[12]{};
    const auto count = CaptureStackBackTrace(0, 12, frames, nullptr);
    char line[1024]{};
    size_t used{};
    const auto image = std::bit_cast<Address>(host->exeBase);
    for (USHORT i = 0; i < count && used < sizeof(line); ++i) {
        const auto at = std::bit_cast<Address>(frames[i]);
        int size{};
        if (at >= image && at - image < host->exeSize) {
            size = std::snprintf(line + used, sizeof(line) - used, " %zX", size_t(at - image));
        } else {
            HMODULE owner{};
            char path[MAX_PATH]{};
            const char* name = "unknown";
            Address base{};
            if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                       GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                   static_cast<LPCSTR>(frames[i]), &owner) &&
                GetModuleFileNameA(owner, path, MAX_PATH - 1)) {
                const char* slash = std::strrchr(path, '\\');
                name = slash ? slash + 1 : path;
                base = std::bit_cast<Address>(owner);
            }
            size = std::snprintf(line + used, sizeof(line) - used, " %s+%zX", name, size_t(at - base));
        }
        if (size < 0)
            break;
        used += static_cast<size_t>(size);
    }
    host->log("MBF installation restart callers%s", line);
}
#endif
std::unique_ptr<grid::Installation> active_order(Byte* b);
// Log text for the old module of a replacement order. Empty for a usual order.
std::string replaced(const grid::Installation& t) {
    return t.replaces.empty() ? std::string() : " replaces=" + t.replaces;
}
grid::Site site_of(Byte* b) {
    auto m = get<std::array<float, 16>>(b, 0x320);
    auto asset = get<std::array<char, 64>>(get<Byte*>(b, 0x318), 0);
    if (!std::isfinite(m[12]) || !std::isfinite(m[14]))
        throw std::runtime_error("invalid position");
    return {std::string(asset.data(), strnlen(asset.data(), asset.size())), m[12], m[14]};
}
// The building with this ID, or null.
Byte* building_at(unsigned id) {
    const auto first = get<Address>(world(), 0x11bb8), last = get<Address>(world(), 0x11bc0);
    if (!first || last < first || (last - first) % 8 || (last - first) / 8 >= 1000000 ||
        id >= (last - first) / 8)
        return nullptr;
    auto* b = get<Byte*>(std::bit_cast<Byte*>(first), static_cast<size_t>(id) * 8);
    return b && get<unsigned>(b, 0) == id ? b : nullptr;
}
bool is_office(Byte* b) {
    auto* def = get<Byte*>(b, 0x318);
    return def && get<unsigned>(def, 0x368) == 0xc;
}
// A finished office that searches for work.
bool works(Byte* office) {
    return is_office(office) && get<float>(office, 0x604) >= 1 && !get<Byte>(office, 0xea8) &&
           get<int>(office, 0xfc8) >= 0;
}
// The same conditions as the vanilla search of an office.
bool wants_reconstruction(Byte* office, Byte* b) {
    const auto wear = get<double>(b, 0xec8);
    return !get<Byte>(office, 0x11bd) && wear > 0 && wear >= get<float>(office, 0xe50);
}
// 0 is new and 1 is fully worn. Call only with verified bindings.
float machine_wear(Byte* b) {
    return reinterpret_cast<float (*)(Byte*, Byte*)>(host->exeBase + priority::machineWearRva)(world(), b);
}

// An assigned office waits for the reconstruction of this building.
bool linked_reconstruction(Byte* b) {
    const auto links = get<Range>(b, 0x880);
    if (!links.valid(8))
        return false;
    for (auto at = links.first; at < links.end; at += 8) {
        auto* office = get<Byte*>(std::bit_cast<Byte*>(at), 0);
        if (office && is_office(office) && wants_reconstruction(office, b))
            return true;
    }
    return false;
}
// An office can request machine replacement while the building also needs reconstruction.
bool reconstruction_first(Byte* b) noexcept {
    try {
        if (!linked_reconstruction(b) || !connections::installation(site_of(b)))
            return false;
        host->log("MBF installation priority id=%u. Reconstruction goes before machine replacement",
                  get<unsigned>(b, 0));
        return true;
    } catch (...) {
        return false;
    }
}
// Add the wear cost of installed modules to an ordinary reconstruction bill (kind 18, building wear)
// or machine replacement bill (kind 19, machine wear). The game preview calls the same builder each
// frame, so only the real start writes a log line.
int add_repair_cost(Byte* b, Byte* output, bool machines, int normal) noexcept {
    // Keep the one-time warning for a missing machine binding on repairable buildings.
    const auto property = !machines          ? queries::repair
                          : machineWearKnown ? queries::machines
                                             : queries::machines | queries::repair;
    if (!grid::may_have_effects(property))
        return normal;
    try {
        const auto stages = get<Range>(output, 0);
        if (!stages.valid(0x21b8))
            throw std::runtime_error("invalid stages");
        const unsigned kind = machines ? 19 : 18;
        Byte* job{};
        unsigned jobs{};
        for (auto at = stages.first; at < stages.end; at += 0x21b8)
            if (get<unsigned>(std::bit_cast<Byte*>(at), 4) == kind) {
                job = std::bit_cast<Byte*>(at);
                ++jobs;
            }
        if (jobs != 1 || (!machines && get<double>(b, 0xec8) == 0))
            return normal;
        auto* def = get<Byte*>(b, 0x318);
        const auto name = get<std::array<char, 64>>(def, 0);
        const std::string asset(name.data(), strnlen(name.data(), name.size()));
        const auto type = get<unsigned>(def, 0x368);
        const auto m = get<std::array<float, 16>>(b, 0x320);
        if (!grid::may_have_effects(asset, type, m[12], m[14], property))
            return normal;
        if (machines && !machineWearKnown)
            throw std::runtime_error("machine wear binding unavailable");
        const double wear = machines ? machine_wear(b) : get<double>(b, 0xec8);
        if (wear == 0)
            return normal;
        auto cost = grid::repair_cost({asset, m[12], m[14]}, type, building_anchor(b, asset, type), wear,
                                      machines ? WearSource::native : WearSource::building);
        if (!cost.modules)
            return normal;
        // A material without delivery must not stop the repair of the building.
        std::erase_if(cost.recipe.materials, [](const grid::Material& item) {
            return resources::supply(item.name) != resources::Supply::delivered;
        });
        const auto work = get<Address>(world(), 0xc368);
        Bill materials;
        for (const auto& item : cost.recipe.materials) {
            const auto resource =
                reinterpret_cast<Lookup>(host->exeBase + 0x2c6380)(world(), item.name.c_str());
            if (!named(resource, item.name))
                throw std::runtime_error("resource lookup failed");
            materials.push_back({resource, 0, item.tonnes});
        }
        const auto range = get<Range>(job, 8);
        if (!range.valid(sizeof(Item)) || range.first == range.end)
            throw std::runtime_error("invalid bill");
        const auto bytes = range.end - range.first;
        auto* data = std::bit_cast<Byte*>(range.first);
        if (!host->readablePtr(data, bytes))
            throw std::runtime_error("unreadable bill");
        Bill native(bytes / sizeof(Item));
        std::memcpy(native.data(), data, bytes);
        const auto merged = add_cost(native, work, cost.recipe.days, materials);
        if (!merged)
            throw std::runtime_error("unexpected bill contents");
        const auto labour = std::find_if(merged->begin(), merged->end(),
                                         [&](const Item& item) { return item.resource == work; });
        if (labour->required >= 2e9F)
            throw std::runtime_error("workdays out of range");
        const int days = static_cast<int>(labour->required);
#ifdef MBF_DEVELOPER_PROBES
        std::string line;
        if (output == b + 0x610) {
            char text[96]{};
            std::snprintf(text, sizeof(text), "%sid=%u wear=%.6g modules=%u workdays=+%.6g",
                          machines ? "machines " : "", get<unsigned>(b, 0), wear, cost.modules,
                          cost.recipe.days);
            line = text;
            for (const auto& item : cost.recipe.materials) {
                std::snprintf(text, sizeof(text), " %s=+%.6gt", item.name.c_str(), item.tonnes);
                line += text;
            }
        }
#endif
        write_bill(job, *merged);
#ifdef MBF_DEVELOPER_PROBES
        if (!line.empty())
            host->log("MBF repair cost %s", line.c_str());
#endif
        return days;
    } catch (const std::exception& e) {
        try {
            if (repairFailures.insert(b).second)
                host->log("MBF repair cost skipped building=%p. %s", static_cast<void*>(b), e.what());
        } catch (...) {
        }
    } catch (...) {
    }
    return normal;
}
int build(Byte* w, Byte* b, Byte machines, Byte* output) {
    const auto* caller = _ReturnAddress();
    auto* pending = request;
    // The native start uses this flag only for this call. Without an office, the player decides.
    if (nativePriority && machines && !pending && w == world() && output == b + 0x610 &&
        caller == host->exeBase + 0x1c1b01 && reconstruction_first(b))
        machines = 0;
    const bool start = !machines && w == world() && output == b + 0x610 && caller == host->exeBase + 0x1c1b01;
    const bool match = start && pending && !pending->applied && b == pending->building;
    // The game can start an active order again. Copy its bill before the builder destroys it.
    std::unique_ptr<grid::Installation> ticket;
    Bill kept;
    if (start && !pending) {
        try {
            ticket = active_order(b);
            Observation observed;
            if (ticket && status(b, ticket->recipe, observed) != Status::other)
                kept.assign(observed.bill().begin(), observed.bill().end());
        } catch (...) {
            kept.clear();
        }
    }
    const int normal = reinterpret_cast<Build>(previousBuild)(w, b, machines, output);
    if (!kept.empty()) {
        try {
            auto* job = firstJob(b);
            if (!job)
                throw std::runtime_error("expected one reconstruction stage");
            write_bill(job, kept);
        } catch (...) {
            inventory_notice(InventoryNotice::bill);
            host->log("MBF installation bill rejected. Inspect native job before continuing.");
            return normal;
        }
        try {
            host->log("MBF installation bill kept after native restart module=%s id=%u active=%u "
                      "supplied work=%g",
                      ticket->module.c_str(), get<unsigned>(b, 0), unsigned(get<Byte>(b, 0x879)),
                      kept.front().supplied);
#ifdef MBF_DEVELOPER_PROBES
            if (tracing_construction(ticket->site.asset))
                log_restart_callers();
#endif
        } catch (...) {
        }
        return static_cast<int>(std::ceil(kept.front().required));
    }
    if (!match) {
        // A module order never gets the repair cost.
        if (w != world() || (pending && pending->building == b))
            return normal;
        return add_repair_cost(b, output, machines != 0, normal);
    }
    try {
        auto* job = firstJob(b);
        if (!job)
            throw std::runtime_error("expected one reconstruction stage");
        write_bill(job, pending->bill);
        pending->applied = true;
        return static_cast<int>(std::ceil(pending->bill.front().required));
    } catch (...) {
        inventory_notice(InventoryNotice::bill);
        host->log("MBF installation bill rejected. Inspect native job before continuing.");
        return normal;
    }
}
std::unique_ptr<grid::Installation> active_order(Byte* b) {
    // Native work can finish on a target with no building definition. Check the order before
    // reading building fields. resolve() still checks the live building and its exact placement.
    const auto site = tracked_site(b);
    if (!site)
        return {};
    auto ticket = connections::installation(*site);
    if (!ticket || ticket->phase != grid::InstallPhase::active || resolve(*ticket) != b ||
        get<float>(b, 0x604) != 1)
        return {};
    return ticket;
}
thread_local FundedCompletion pendingFunding{};
void release_order(Byte* w, Byte* b) {
    pendingFunding = {};
    FundedCompletion current;
    // A cancellation can call the same cleanup routine from another site.
    if (_ReturnAddress() == host->exeBase + 0x174a56 && w == world()) {
        try {
            if (auto ticket = active_order(b); ticket && get<Byte>(b, 0x879) && get<int>(w, 0x5e4) > 0) {
                const auto flags = get<uint16_t>(b, 0x608);
                Observation observed;
                const auto state = status(b, ticket->recipe, observed);
                const bool recorded = current.record(observed.key(b, *ticket), flags, state, observed.bill());
                host->log("MBF installation release module=%s id=%u flags=%04x funded=%d",
                          ticket->module.c_str(), get<unsigned>(b, 0), unsigned(flags), int(recorded));
            }
        } catch (...) {
            current = {};
            host->log("MBF installation funding unavailable. Require full bill.");
            inventory_notice(InventoryNotice::bill);
        }
    }
    reinterpret_cast<Repair>(previousRelease)(w, b);
    pendingFunding = current;
}
void repair(Byte* w, Byte* b) {
    // Native completion clears +879 before the repair call. The stage still exists.
    if (_ReturnAddress() == host->exeBase + 0x1c23e4) {
        auto funded = pendingFunding;
        pendingFunding = {};
        try {
            if (auto ticket = active_order(b)) {
                Observation observed;
                const auto state = status(b, ticket->recipe, observed);
                if (state != Status::other) {
                    const bool paid = funded.take(observed.key(b, *ticket), state, observed.bill());
                    const bool complete = (state == Status::finished || paid) &&
                                          connections::transition(*ticket, grid::InstallPhase::complete);
                    const auto id = get<unsigned>(b, 0);
                    host->log("MBF installation native completion verified=%d repair skipped module=%s%s "
                              "id=%u full=%d funded=%d",
                              int(complete), ticket->module.c_str(), replaced(*ticket).c_str(), id,
                              int(state == Status::finished), int(paid));
#ifdef MBF_DEVELOPER_PROBES
                    for (size_t i = 0; i < observed.count; ++i) {
                        const auto& item = observed.items[i];
                        host->log("MBF installation bill id=%u item=%zu supplied=%.9g required=%.9g", id, i,
                                  item.supplied, item.required);
                    }
#endif
                    return;
                }
                inventory_notice(InventoryNotice::bill);
                host->log("MBF installation bill mismatch module=%s", ticket->module.c_str());
            }
        } catch (...) {
            inventory_notice(InventoryNotice::bill);
            host->log("MBF installation completion identity unavailable");
        }
    }
    reinterpret_cast<Repair>(previousRepair)(w, b);
}
// Record the native state before the order stops. A value of -1 is not available.
void log_lost(Byte* b, const grid::Installation& ticket) noexcept {
    try {
#ifdef MBF_DEVELOPER_PROBES
        int jobs = -1, kind = -1, items = -1, offices = -1;
        float required = -1;
        const auto stages = get<Range>(b, 0x610);
        if (stages.valid(0x21b8)) {
            jobs = static_cast<int>((stages.end - stages.first) / 0x21b8);
            if (jobs > 0) {
                auto* job = std::bit_cast<Byte*>(stages.first);
                kind = static_cast<int>(get<unsigned>(job, 4));
                const auto range = get<Range>(job, 8);
                if (range.valid(sizeof(Item))) {
                    items = static_cast<int>((range.end - range.first) / sizeof(Item));
                    if (items > 0)
                        required = get<Item>(std::bit_cast<Byte*>(range.first), 0).required;
                }
            }
        }
        const auto links = get<Range>(b, 0x880);
        if (links.valid(8))
            offices = static_cast<int>((links.end - links.first) / 8);
        host->log("MBF installation lost id=%u module=%s active=%u EA8=%u jobs=%d kind=%d items=%d "
                  "firstRequired=%g offices=%d funded=%04x",
                  get<unsigned>(b, 0), ticket.module.c_str(), unsigned(get<Byte>(b, 0x879)),
                  unsigned(get<Byte>(b, 0xea8)), jobs, kind, items, required, offices,
                  unsigned(get<uint16_t>(b, 0x608)));
#else
        host->log("MBF installation lost id=%u module=%s", get<unsigned>(b, 0), ticket.module.c_str());
#endif
    } catch (...) {
        host->log("MBF installation lost module=%s. State unreadable.", ticket.module.c_str());
    }
}
// Queued orders that wait for wear, with the first time at zero wear.
// The grid and the connection orders count generations separately.
using WaitKey = std::pair<bool, uint64_t>;
std::map<WaitKey, uint64_t> wearWaits;
WaitKey wait_key(const grid::Installation& ticket) {
    return {ticket.spot.empty(), ticket.generation};
}
// Module orders that have a log line for a kept bill.
std::set<WaitKey> keptBills;
// Queued orders that have a log line for an unknown material.
std::set<WaitKey> unknownOrders;
// After a wear increase of one day or more, the game calculates the active reconstruction bill
// again in place. A module order must keep its own bill.
void increase_wear(Byte* w, Byte* b) noexcept {
    try {
        if (w == world()) {
            const auto ticket = active_order(b);
            if (ticket && status(b, ticket->recipe) != Status::other) {
                try {
                    if (keptBills.insert(wait_key(*ticket)).second)
                        host->log("MBF installation bill kept after wear increase module=%s id=%u",
                                  ticket->module.c_str(), get<unsigned>(b, 0));
                } catch (...) {
                }
                return;
            }
        }
    } catch (...) {
    }
    reinterpret_cast<Repair>(previousIncrease)(w, b);
}
constexpr unsigned scanBatch = 64, profileBatch = 8, scanLimit = 1024;
struct Offices {
    OfficeIndex ids;
    unsigned next{}, remaining{};
    bool complete{}, updating{};
    bool available() const {
        return complete && !updating;
    }
} offices;

// Constructors also run for roads and before the game assigns the final ID.
// Keep only address values until the next refresh. Do not read through them.
struct OfficeChanges {
    std::mutex guard;
    std::set<uintptr_t> pending;
    bool watching{}, removed{};
    void reset(bool enabled) {
        std::lock_guard lock(guard);
        pending.clear();
        removed = false;
        watching = enabled;
    }
} officeChanges;

std::span<Byte* const> checked_building_list() {
    const auto first = get<Address>(world(), 0x11bb8), last = get<Address>(world(), 0x11bc0);
    if (last < first || (last - first) % 8 || (last - first) / 8 >= 1000000 ||
        (last != first && (!first || !host->readablePtr(std::bit_cast<Byte*>(first), last - first))))
        throw std::runtime_error("invalid building list");
    return {std::bit_cast<Byte* const*>(first), (last - first) / 8};
}
void update_offices() {
    std::lock_guard lock(officeChanges.guard);
    auto& pending = officeChanges.pending;
    if (!officeChanges.removed && pending.empty()) {
        offices.updating = false;
        return;
    }
    offices.updating = true;
    const auto list = checked_building_list();
    if (officeChanges.removed) {
        // A single demolition can shift every later office down one slot.
        // Match the exact address in the live list before changing a slot number.
        OfficeIndex shifted;
        std::erase_if(offices.ids, [&](const auto& entry) {
            const auto [id, address] = entry;
            if (id < list.size() && reinterpret_cast<uintptr_t>(list[id]) == address)
                return false;
            if (id && id <= list.size() && reinterpret_cast<uintptr_t>(list[id - 1]) == address)
                shifted.emplace(id - 1, address);
            else
                pending.insert(address);
            return true;
        });
        offices.ids.merge(shifted);
        officeChanges.removed = false;
    }
    // Most new buildings are near the end. Bound searches after a large edit.
    for (unsigned n = 0; n < 4 && !pending.empty(); ++n) {
        const auto address = *pending.begin();
        pending.erase(pending.begin());
        const auto found = std::find(list.rbegin(), list.rend(), std::bit_cast<Byte*>(address));
        if (found != list.rend()) {
            const auto id = static_cast<unsigned>(found.base() - list.begin() - 1);
            auto* b = *found;
            if (get<unsigned>(b, 0) == id && is_office(b))
                offices.ids[id] = address;
            else
                offices.ids.erase(id);
        }
    }
    offices.updating = !pending.empty();
}

// Share values only during one input refresh. The next refresh sees new settings,
// timer changes and any changes to the native list. Never cache an office pointer.
struct OfficeSample {
    unsigned id;
    float x, z, timer, reconstruction, machines;
    int range;
    bool buildingsEnabled, machinesEnabled;
};
class OfficeSamples {
  public:
    const std::vector<OfficeSample>& read() {
        if (sampled_ || offices.ids.empty())
            return rows_;
        const auto list = checked_building_list();
        rows_.reserve(offices.ids.size());
        for (const auto& [id, address] : offices.ids) {
            if (id >= list.size())
                continue;
            const auto* office = list[id];
            if (reinterpret_cast<uintptr_t>(office) != address || !host->readablePtr(office, 0x11be) ||
                value<unsigned>(office, 0) != id || !(value<float>(office, 0x604) >= 1) ||
                value<Byte>(office, 0xea8) || value<int>(office, 0xfc8) < 0)
                continue;
            const auto* def = value<Byte*>(office, 0x318);
            if (!def || !host->readablePtr(def + 0x368, sizeof(unsigned)) ||
                value<unsigned>(def, 0x368) != 0xc)
                continue;
            rows_.push_back({id, value<float>(office, 0x350), value<float>(office, 0x358),
                             value<float>(office, 0xfc0), value<float>(office, 0xe50),
                             value<float>(office, 0xe54), value<int>(office, 0xfc8),
                             !value<Byte>(office, 0x11bd), !value<Byte>(office, 0x11bc)});
        }
        sampled_ = true;
        return rows_;
    }

  private:
    // The caller checks the full range before the first read.
    template <class T> static T value(const Byte* base, size_t offset) {
        T result;
        std::memcpy(&result, base + offset, sizeof(T));
        return result;
    }
    bool sampled_{};
    std::vector<OfficeSample> rows_;
};
// Only automatic calls for an active category order use the machine option.
// The original function still checks structural wear and registers both links.
using Assign = void (*)(Byte*, Byte*, Byte*, float, Byte, Byte);
void assign_office(Byte* w, Byte* office, Byte* b, float distance, Byte automatic, Byte notify) {
    if (automatic && categorySearch && b && office && w == world()) {
        try {
            // Some native work targets have no building definition or module inventory.
            if (get<Byte>(b, 0x879) && get<Byte*>(b, 0x318) && grid::servicing(site_of(b))) {
                auto ticket = active_order(b);
                if (ticket && !ticket->service.empty() && (!works(office) || get<Byte>(office, 0x11bc)))
                    return;
            }
        } catch (...) {
            host->log("MBF cannot check maintenance assignment");
        }
    }
    reinterpret_cast<Assign>(previousAssignment)(w, office, b, distance, automatic, notify);
}
bool in_search(const grid::Site& site, Byte* office, float wear) {
    if (!works(office) || !grid::service_due(wear, !get<Byte>(office, 0x11bc), get<float>(office, 0xe54)))
        return false;
    const auto m = get<std::array<float, 16>>(office, 0x320);
    const auto range = get<int>(office, 0xfc8);
    return std::hypot(site.x - m[12], site.z - m[14]) <= static_cast<float>(range);
}
void scan_category(unsigned index, double date, OfficeSamples& samples) {
    auto* b = building_at(index);
    if (!b || get<float>(b, 0x604) != 1 || !get<Byte>(b, 0xeb2) || get<Byte>(b, 0xea8))
        return;
    auto* def = get<Byte*>(b, 0x318);
    if (!def || !get<Byte>(def, 0xa00))
        return;
    const auto site = site_of(b);
    const auto type = get<unsigned>(def, 0x368);
    if (!grid::supports_profile(site.asset))
        return;
    const auto anchor = building_anchor(b, site.asset, type);
    auto rows = grid::maintenance(site, type, anchor, date);
    // Always advance wear. Read the native job fields only if service is possible.
    if (!offices.available() || offices.ids.empty())
        return;
    std::erase_if(rows, [](const auto& row) { return row.busy || !(row.cost.days > 0); });
    if (rows.empty() || get<int>(world(), 0x5cc) == 0 || get<Byte>(b, 0x879) || !(get<double>(b, 0xec8) > 0))
        return;
    std::ranges::sort(rows, std::greater{}, &grid::ServiceRow::wear);
    for (const auto& row : rows) {
        const auto wants = [&](const OfficeSample& office) {
            const auto wear = static_cast<float>(row.wear);
            if (office.id == index || !grid::service_due(wear, office.machinesEnabled, office.machines) ||
                std::hypot(site.x - office.x, site.z - office.z) > static_cast<float>(office.range))
                return false;
            // Confirm a match against the live building before placing an order.
            auto* live = building_at(office.id);
            return live && live != b && in_search(site, live, wear);
        };
        if (std::ranges::any_of(samples.read(), wants) && grid::order_service(site, type, anchor, row))
            break;
    }
}
void scan_categories(std::span<const unsigned> candidates, OfficeSamples& samples) {
    const auto year = get<int>(world(), 0x5bc), day = get<int>(world(), 0x5b8);
    const auto time = get<float>(world(), 0x5c4);
    if (year < 1000 || year > 3000 || day < 0 || day >= 365 || !(time >= 0 && time <= 60))
        return;
    const double date = year * 365. + day + time / 60.;
    for (const auto index : candidates) {
        try {
            scan_category(index, date, samples);
        } catch (const std::exception& e) {
            host->log("MBF category scan skipped id=%u. %s", index, e.what());
        }
    }
}
// Use one pass for both searches. Validate the two field ranges once per building.
// Check each selected ID again before using it for maintenance or office assignment.
void scan_buildings(bool categories, OfficeSamples& samples) {
    const auto first = get<Address>(world(), 0x11bb8), last = get<Address>(world(), 0x11bc0);
    if ((!first && last) || last < first || (last - first) % 8 || (last - first) / 8 >= 1000000)
        throw std::runtime_error("invalid building list");
    const auto count = static_cast<unsigned>((last - first) / 8);
    const auto end = std::min(count, offices.next + std::min(scanBatch, offices.remaining));
    // Repair only the slots in this batch. Never replace newly discovered offices
    // with an older snapshot when the maintenance cursor wraps.
    offices.ids.erase(offices.ids.lower_bound(count), offices.ids.end());
    std::array<unsigned, profileBatch> candidates{};
    size_t used{};
    while (offices.next < end && used < candidates.size()) {
        const auto id = offices.next++;
        --offices.remaining;
        auto* slot = std::bit_cast<Byte*>(first) + static_cast<size_t>(id) * 8;
        if (!host->readablePtr(slot, sizeof(Byte*)))
            continue;
        Byte* b{};
        std::memcpy(&b, slot, sizeof(b));
        if (!b) {
            offices.ids.erase(id);
            continue;
        }
        if (!host->readablePtr(b, 0x318 + sizeof(Byte*)))
            continue;
        unsigned index{};
        Byte* def{};
        std::memcpy(&index, b, sizeof(index));
        std::memcpy(&def, b + 0x318, sizeof(def));
        if (index != id || !def || !host->readablePtr(def, 0x368 + sizeof(unsigned)))
            continue;
        unsigned type{};
        std::memcpy(&type, def + 0x368, sizeof(type));
        if (type == 0xc)
            offices.ids[id] = reinterpret_cast<uintptr_t>(b);
        else
            offices.ids.erase(id);
        const auto* name = reinterpret_cast<const char*>(def);
        if (categories && grid::supports_profile({name, strnlen(name, 64)}))
            candidates[used++] = id;
    }
    if (offices.next >= count) {
        offices.next = offices.remaining = 0;
        if (!offices.complete)
            officeChanges.reset(true);
        offices.complete = true;
    }
    if (used)
        scan_categories(std::span(candidates).first(used), samples);
}
// The hold of one building with a queued head.
struct Turns {
    maintenance::Hold hold;
    maintenance::Turn turn{};
    uint64_t last{};
    bool sampled{};
};
std::map<grid::Site, Turns> turns;
const char* turn_name(maintenance::Turn turn) {
    return turn == maintenance::Turn::reconstruction ? "building reconstruction" : "machine replacement";
}
// True while the building waits for the game's own work.
bool held(const grid::Installation& ticket, Byte* b, uint64_t now, OfficeSamples& samples) {
    auto& entry = turns[ticket.site];
    const uint64_t elapsed = entry.sampled && get<int>(world(), 0x5cc) != 0 ? now - entry.last : 0;
    entry.last = now;
    entry.sampled = true;
    const auto& officesNow = samples.read();
    const auto target = get<unsigned>(b, 0);
    const auto wear = get<double>(b, 0xec8);
    std::optional<float> machines;
    std::vector<maintenance::Office> wanting;
    wanting.reserve(officesNow.size());
    for (const auto& office : officesNow) {
        if (office.id == target)
            continue;
        if (office.machinesEnabled && !machines)
            machines = machine_wear(b);
        wanting.push_back(
            {office.id, office.timer, office.buildingsEnabled && wear > 0 && wear >= office.reconstruction,
             office.machinesEnabled && machines && *machines > 0 && *machines >= office.machines, wear > 0});
    }
    const bool expired = entry.hold.expired();
    const auto turn = entry.hold.update(wanting, elapsed);
    if (turn != entry.turn) {
        const auto id = get<unsigned>(b, 0);
        if (turn != maintenance::Turn::module)
            host->log("MBF installation hold id=%u for %s", id, turn_name(turn));
        else
            host->log("MBF installation hold ends id=%u%s", id,
                      !expired && entry.hold.expired() ? " at the time limit" : "");
        entry.turn = turn;
    }
    if (turn == maintenance::Turn::module)
        return false;
    // The game refuses an office while the wear is zero. The flush adds no wear.
    if (turn == maintenance::Turn::machines && get<double>(b, 0xec8) == 0 && get<double>(b, 0xeb8) > 0)
        reinterpret_cast<void (*)(Byte*, Byte*, double)>(host->exeBase + priority::wearFlushRva)(world(), b,
                                                                                                 0.0);
    return true;
}
void start_order(const grid::Installation& ticket, Byte* b, uint64_t now, OfficeSamples& samples) {
    const auto links = get<Range>(b, 0x880);
    auto* def = get<Byte*>(b, 0x318);
    // A native job has its turn. The order waits.
    if (get<Byte>(b, 0x879) || get<Byte>(b, 0xea8)) {
        turns.erase(ticket.site);
        return;
    }
    if (get<int>(world(), 0x5e4) <= 0 || !get<Byte>(b, 0xeb2) || !get<Byte>(def, 0xa00) || !links.valid(8) ||
        links.first != links.end || get<float>(b, 0x604) != 1.0F || request)
        return;
    // A mod of a saved order can be missing. The order waits. The player can cancel it.
    if (resources::has_unknown(ticket.recipe)) {
        turns.erase(ticket.site);
        if (unknownOrders.insert(wait_key(ticket)).second) {
            signals::order(ticket, MBF_EVENT_ORDER_PAUSED);
            host->log("MBF installation waits, unknown material module=%s id=%u", ticket.module.c_str(),
                      get<unsigned>(b, 0));
        }
        return;
    }
    if (unknownOrders.erase(wait_key(ticket)))
        signals::order(ticket, MBF_EVENT_ORDER_RESUMED);
    if (nativePriority) {
        try {
            if (!offices.available() || held(ticket, b, now, samples))
                return;
        } catch (const std::exception& e) {
            host->log("MBF installation priority deferred. %s", e.what());
            return;
        }
    }
    // Wait a short time for wear. Never change wear for registration.
    // The native start moves the deferred wear at +EB8 to +EC8.
    const auto wear = get<double>(b, 0xec8);
    const auto deferred = get<double>(b, 0xeb8);
    if (!std::isfinite(wear) || wear < 0 || wear > 1 || !std::isfinite(deferred) || deferred < 0)
        throw std::runtime_error("invalid building wear");
    const bool worn = wear > 0 || deferred > 0;
    if (!worn) {
        const auto [since, added] = wearWaits.try_emplace(wait_key(ticket), now);
        if (added)
            host->log("MBF installation waits for wear id=%u module=%s", get<unsigned>(b, 0),
                      ticket.module.c_str());
        if (now - since->second < 5000)
            return;
    }
    auto work = get<Address>(world(), 0xc368);
    Request pending{b, {{work, 0, ticket.recipe.days}}};
    pending.category = !ticket.service.empty();
#ifdef MBF_DEVELOPER_PROBES
    pending.trace = tracing_construction(ticket.site.asset);
#endif
    for (const auto& item : ticket.recipe.materials) {
        auto resource = reinterpret_cast<Lookup>(host->exeBase + 0x2c6380)(world(), item.name.c_str());
        pending.bill.push_back({resource, 0, item.tonnes});
    }
    if (inspect(pending.bill, work, ticket.recipe, named) != Status::working)
        throw std::runtime_error("resource lookup failed");
    if (!connections::transition(ticket, grid::InstallPhase::active))
        return;
    wearWaits.erase(wait_key(ticket));
    turns.erase(ticket.site);
    struct Scope {
        ~Scope() {
            request = nullptr;
        }
    } scope;
    request = &pending;
    reinterpret_cast<Start>(host->exeBase + 0x1c1a50)(world(), b, 0, 1);
    request = nullptr;
    auto active = ticket;
    active.phase = grid::InstallPhase::active;
    if (!pending.applied || status(b, ticket.recipe) != Status::working || !get<Byte>(b, 0x879)) {
        connections::abandon(active);
        inventory_notice(InventoryNotice::installation);
        host->log("MBF installation start failed. Check native reconstruction state. No module installed.");
        return;
    }
    if (!worn)
        host->log("MBF installation starts at zero wear id=%u. Assign an office after the wear increases "
                  "or fund the order",
                  get<unsigned>(b, 0));
    auto assigned = get<Range>(b, 0x880);
    if (pending.category)
        host->log("MBF category service id=%u category=%s categoryWear=%g searchScore=%g",
                  get<unsigned>(b, 0), ticket.service.c_str(), ticket.serviceWear,
                  priority::order_search(true).score);
    host->log("MBF installation started id=%u slot=%u module=%s%s work=%g materials=%zu wear=%.17g "
              "offices=%zu",
              get<unsigned>(b, 0), ticket.slot, ticket.module.c_str(), replaced(ticket).c_str(),
              ticket.recipe.days, ticket.recipe.materials.size(), get<double>(b, 0xec8),
              (assigned.end - assigned.first) / 8);
}
// Time without maintenance before the existing orders complete, and the permitted gap between samples.
constexpr uint64_t offDelay = 2000, offGap = 1000;
uint64_t nextService{}, sampled{};
std::optional<uint64_t> offSince;
// Completes an order without cost. The next service call installs the module.
void complete_free(const grid::Installation& ticket, Byte* b) {
    auto next = ticket;
    if (next.phase == grid::InstallPhase::queued) {
        if (!connections::transition(next, grid::InstallPhase::active))
            return;
        next.phase = grid::InstallPhase::active;
    }
    if (!connections::transition(next, grid::InstallPhase::complete))
        return;
    wearWaits.erase(wait_key(ticket));
    turns.erase(ticket.site);
    host->log("MBF installation completed free, maintenance off module=%s id=%u", ticket.module.c_str(),
              get<unsigned>(b, 0));
}
// The bill hook alone is enough for the repair cost.
bool hook_bill() {
    const bool hooked =
        previousBuild ||
        (host->exeBase && host->exeSize == 0xae9000 && host->readablePtr && matches(0x2c6380, lookup) &&
         matches(0xc9690, grow) && matches(0x1c1afc, buildCall) &&
         install_chain(host, 0x1c0a30, builder, reinterpret_cast<void*>(&build), &previousBuild,
                       "MBF installation bill"));
    report(Route::bill, hooked);
    machineWearKnown =
        hooked && priority::bindings([](size_t rva, const auto& bytes) { return matches(rva, bytes); });
    if (hooked)
        resources::set_check(check_material);
    return hooked;
}
} // namespace
void start_repair_bill(const TsmHost& loader) noexcept {
    if (host)
        return;
    host = &loader;
    const bool hooked = hook_bill();
    if (hooked)
        try {
            grid::set_recipe_reader(read_recipe);
        } catch (...) {
            loader.log("MBF cannot load installation recipes");
        }
    loader.log("MBF repair cost %s", hooked ? "ready" : "disabled. Binding unavailable");
}
bool module_order_active(const Byte* building) noexcept {
    if (!ready || !building)
        return false;
    try {
        auto* b = const_cast<Byte*>(building);
        const auto ticket = active_order(b);
        return ticket && status(b, ticket->recipe) != Status::other;
    } catch (...) {
        return false;
    }
}
void publish_offices(OfficeIndex index) noexcept {
    if (!ready || !nativePriority)
        return;
    offices = {};
    offices.ids = std::move(index);
    offices.complete = true;
    officeChanges.reset(true);
    host->log("MBF construction offices ready. Count=%zu", offices.ids.size());
}
// New maps and saves without module data have no inventory pass to reuse.
void discover_offices() noexcept {
    if (!ready || !nativePriority)
        return;
    try {
        const auto list = checked_building_list();
        OfficeIndex index;
        // A definition can serve many buildings. The cache lasts only for this synchronous load.
        std::unordered_map<const Byte*, bool> types;
        for (unsigned id = 0; id < list.size(); ++id) {
            const auto* building = list[id];
            if (!building)
                continue;
            if (!host->readablePtr(building, 0x318 + sizeof(Byte*)))
                throw std::runtime_error("unreadable building");
            unsigned observed{};
            const Byte* def{};
            std::memcpy(&observed, building, sizeof(observed));
            std::memcpy(&def, building + 0x318, sizeof(def));
            if (observed != id)
                throw std::runtime_error("temporary building ID");
            if (!def)
                continue;
            const auto [it, added] = types.try_emplace(def);
            if (added)
                it->second = get<unsigned>(def, 0x368) == 0xc;
            if (it->second)
                index.emplace(id, reinterpret_cast<uintptr_t>(building));
        }
        publish_offices(std::move(index));
    } catch (...) {
        offices = {};
        host->log("MBF construction office search deferred.");
    }
}
void office_building_changed(const Byte* building, bool created) noexcept {
    if (!building)
        return;
    try {
        std::lock_guard lock(officeChanges.guard);
        if (!officeChanges.watching)
            return;
        const auto address = reinterpret_cast<uintptr_t>(building);
        if (created)
            officeChanges.pending.insert(address);
        else {
            officeChanges.pending.erase(address);
            officeChanges.removed = true;
        }
    } catch (...) {
        // The maintenance pass also checks each slot.
        host->log("MBF construction office update deferred.");
    }
}
void reset_installation() noexcept {
    officeChanges.reset(false);
    offices = {};
    turns.clear();
    wearWaits.clear();
    keptBills.clear();
    unknownOrders.clear();
    repairFailures.clear();
    nextService = sampled = 0;
    offSince.reset();
}
void service_installation(uint64_t now) noexcept {
    if (!host)
        return;
    const bool due = now >= nextService;
    if (!due && !offices.remaining && !offices.updating)
        return;
    const bool off = maintenance_off();
    try {
        if (due) {
            nextService = now + 250;
            grid::set_free(requested && off);
        }
        if (!ready)
            return;
        OfficeSamples samples;
        // Continue a partial search on subsequent frames. Only the 250 ms tick can
        // start another pass or advance the work queue. Never catch up in one frame.
        const bool usable = grid::usable();
        if (usable)
            update_offices();
        if (off || !usable)
            offices.remaining = 0;
        else if (categorySearch || !due) {
            if (due)
                offices.remaining = scanLimit;
            try {
                scan_buildings(categorySearch, samples);
            } catch (const std::exception& e) {
                offices.remaining = 0;
                host->log("MBF category scan skipped. %s", e.what());
            }
        }
        if (!due)
            return;
        const auto tickets = connections::installations();
        for (const auto& t : grid::take_dropped())
            host->log("MBF installation dropped from queue module=%s%s. No room or missing requirement",
                      t.module.c_str(), replaced(t).c_str());
        const auto waits = [&](const grid::Site& site) {
            const auto it = std::ranges::lower_bound(tickets, site, {}, &grid::Installation::site);
            return it != tickets.end() && it->site == site && it->phase == grid::InstallPhase::queued;
        };
        std::erase_if(turns, [&](const auto& entry) { return !waits(entry.first); });
        if (!categorySearch) {
            if (!off && nativePriority && usable &&
                std::any_of(tickets.begin(), tickets.end(), [](const grid::Installation& ticket) {
                    return ticket.phase == grid::InstallPhase::queued;
                })) {
                offices.remaining = scanLimit;
                scan_buildings(false, samples);
            } else
                offices.remaining = 0;
        }
        // The setting can be zero for a short time during a load. A gap in the samples, or no order,
        // starts the time again.
        if (!off || tickets.empty() || now - sampled > offGap)
            offSince.reset();
        if (off && !tickets.empty() && !offSince)
            offSince = now;
        sampled = now;
        const bool settled = offSince && now - *offSince >= offDelay;
        for (const auto& ticket : tickets) {
            try {
                auto* b = resolve(ticket);
                if (!b || (ticket.phase != grid::InstallPhase::queued && get<float>(b, 0x604) != 1))
                    throw std::runtime_error("building unavailable");
                if (!ticket.service.empty() && off && ticket.phase != grid::InstallPhase::complete) {
                    if (settled && !get<Byte>(b, 0x879))
                        connections::abandon(ticket);
                    continue;
                }
                switch (ticket.phase) {
                case grid::InstallPhase::queued:
                    if (!off)
                        start_order(ticket, b, now, samples);
                    else if (settled && !get<Byte>(b, 0x879) && !get<Byte>(b, 0xea8) &&
                             get<float>(b, 0x604) == 1)
                        complete_free(ticket, b);
                    break;
                case grid::InstallPhase::active:
                    // Without maintenance, the game releases the job. The order is not lost.
                    if (off) {
                        if (settled && !get<Byte>(b, 0x879))
                            complete_free(ticket, b);
                        break;
                    }
                    if (!get<Byte>(b, 0x879) || status(b, ticket.recipe) == Status::other) {
                        log_lost(b, ticket);
                        throw std::runtime_error("native order cancelled or changed");
                    }
                    break;
                case grid::InstallPhase::complete:
                    if (get<Byte>(b, 0x879) || get<Byte>(b, 0xea8))
                        break;
                    if (!ticket.spot.empty()) {
                        activate_connection(ticket, b);
                        break;
                    }
                    if (!grid::activate(ticket))
                        break; // A linked consumer can be busy with another building.
                    host->log("MBF installation activation submitted module=%s%s id=%u slot=%u",
                              ticket.module.c_str(), replaced(ticket).c_str(), get<unsigned>(b, 0),
                              ticket.slot);
                    break;
                }
            } catch (const std::exception& e) {
                wearWaits.erase(wait_key(ticket));
                connections::abandon(ticket);
                inventory_notice(InventoryNotice::installation);
                host->log("MBF installation stopped module=%s%s. %s", ticket.module.c_str(),
                          replaced(ticket).c_str(), e.what());
            }
        }
        if (!keptBills.empty() || !unknownOrders.empty() || !wearWaits.empty()) {
            std::map<WaitKey, grid::InstallPhase> phases;
            for (const auto& ticket : tickets)
                phases.emplace(wait_key(ticket), ticket.phase);
            for (auto* logged : {&keptBills, &unknownOrders})
                std::erase_if(*logged, [&](const WaitKey& key) { return !phases.contains(key); });
            std::erase_if(wearWaits, [&](const auto& wait) {
                const auto it = phases.find(wait.first);
                return it == phases.end() || it->second != grid::InstallPhase::queued;
            });
        }
    } catch (...) {
        inventory_notice(InventoryNotice::installation);
        host->log("MBF installation unavailable");
    }
}
const wchar_t* queue_status(const grid::Site& site, const Byte* building) noexcept {
    try {
        if (!ready || !building)
            return nullptr;
        const auto head = connections::installation(site);
        if (!head || head->phase != grid::InstallPhase::queued)
            return nullptr;
        auto* b = const_cast<Byte*>(building);
        // The order completes in a short time.
        if (maintenance_off())
            return nullptr;
        if (get<Byte>(b, 0x879) || get<Byte>(b, 0xea8))
            return L"Native job in progress.";
        if (resources::has_unknown(head->recipe))
            return L"Unknown material. Cancel the order.";
        const auto found = turns.find(site);
        if (found == turns.end() || found->second.turn == maintenance::Turn::module)
            return nullptr;
        return found->second.turn == maintenance::Turn::reconstruction
                   ? L"Waiting for building reconstruction."
                   : L"Waiting for machine replacement.";
    } catch (...) {
        return nullptr;
    }
}
void set_delivery(int (*delivers)(const char*)) noexcept {
    delivery = delivers;
    resources::forget();
}
bool maintenance_off() noexcept {
    try {
        return host && host->exeBase && host->exeSize == 0xae9000 && host->readablePtr &&
               get<int>(world(), 0x5e4) <= 0;
    } catch (...) {
        return false;
    }
}
bool construction_enabled() noexcept {
    return requested;
}
bool construction_requested() noexcept {
    return requested && !maintenance_off();
}
bool construction_available() noexcept {
    return ready;
}
// The permanent conditions of start_order().
const wchar_t* construction_refusal(const Byte* b) noexcept {
    try {
        if (!ready)
            return L"Construction unavailable";
        auto* building = const_cast<Byte*>(b);
        if (!get<Byte>(get<Byte*>(building, 0x318), 0xa00) || !get<Byte>(building, 0xeb2))
            return L"This building has no maintenance.";
        return nullptr;
    } catch (...) {
        return L"Construction unavailable";
    }
}
void start_installation(const TsmHost& loader, bool input) noexcept {
    requested = true;
    if (host)
        return;
    host = &loader;
    constexpr Byte start[]{0x48, 0x8b, 0xc4, 0x48, 0x89, 0x50, 0x10, 0x48,
                           0x89, 0x48, 0x08, 0x55, 0x56, 0x57, 0x41, 0x54};
    constexpr Byte reset[]{0x40, 0x53, 0x48, 0x83, 0xec, 0x30, 0x33, 0xc0, 0x48,
                           0x8b, 0xda, 0x48, 0x89, 0x82, 0xc8, 0x0e, 0,    0};
    constexpr Byte repairCall[]{0xe8, 0x9c, 0xe4, 0xff, 0xff};
    constexpr Byte classifier[]{0x40, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55,
                                0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xec, 0x70};
    constexpr Byte classifyCall[]{0xe8, 0x65, 0x42, 0x05, 0};
    constexpr Byte increase[]{0x48, 0x8b, 0xc4, 0x57, 0x41, 0x54, 0x41, 0x55,
                              0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xec, 0x50};
    constexpr Byte increaseCall[]{0xe8, 0x1b, 0x0d, 0, 0};
    constexpr Byte release[]{0x48, 0x8b, 0xc4, 0x48, 0x89, 0x50, 0x10, 0x48, 0x89,
                             0x48, 0x08, 0x55, 0x53, 0x56, 0x57, 0x41, 0x54};
    constexpr Byte funding[]{0x44, 0x38, 0xbf, 0x08, 0x06, 0, 0, 0x0f, 0x85, 0x79, 0x18, 0, 0,
                             0x44, 0x38, 0xbf, 0x09, 0x06, 0, 0, 0x0f, 0x85, 0x6c, 0x18, 0, 0};
    constexpr Byte work[]{0x41, 0x0f, 0x28, 0xc7, 0xf3, 0x0f, 0x59, 0x42, 0x0c, 0xf3, 0x0f, 0x11, 0x42, 0x08};
    constexpr Byte done[]{0x44, 0x0f, 0x2f, 0xff, 0x0f, 0x82, 0x1e, 0x13, 0, 0};
    constexpr Byte threshold[]{0x72, 0xf9, 0x7f, 0x3f};
    constexpr Byte releaseCall[]{0xe8, 0x1a, 0x53, 0, 0, 0x45, 0x84, 0xe4, 0x0f, 0x84, 0xf1, 0, 0, 0};
    constexpr Byte clear[]{0x66, 0xc7, 0x87, 0x08, 0x06, 0, 0, 0, 0};
    constexpr Byte finishCall[]{0xe8, 0x48, 0xd8, 0x04, 0};
    ready = input && loader.exeBase && loader.exeSize == 0xae9000 && loader.readablePtr &&
            matches(0x1c1a50, start) && matches(0x2c6380, lookup) && matches(0xc9690, grow) &&
            matches(0x1c1afc, buildCall) && matches(0x1c23df, repairCall) && matches(0x1c0880, reset) &&
            matches(0x1c2096, classifyCall) && matches(0x1c05d0, increaseCall) &&
            install_chain(host, 0x1c12f0, increase, reinterpret_cast<void*>(&increase_wear),
                          &previousIncrease, "MBF installation wear bill") &&
            install_chain(host, 0x216300, classifier, reinterpret_cast<void*>(&classify), &previousClassify,
                          "MBF installation office search") &&
            install_chain(host, 0x1c0880, reset, reinterpret_cast<void*>(&repair), &previousRepair,
                          "MBF installation completion") &&
            install_chain(host, 0x1c0a30, builder, reinterpret_cast<void*>(&build), &previousBuild,
                          "MBF installation bill");
    if (input)
        report(Route::construction, ready);
    const bool funded = ready && matches(0x171dc3, funding) && matches(0x17475b, work) &&
                        matches(0x174792, done) && matches(0x9514fc, threshold) &&
                        matches(0x174a51, releaseCall) && matches(0x179f71, clear) &&
                        matches(0x174b43, finishCall) &&
                        install_chain(host, 0x179d70, release, reinterpret_cast<void*>(&release_order),
                                      &previousRelease, "MBF installation funding");
    loader.log("MBF installation funding %s", funded ? "ready" : "unavailable. Require full bill.");
    nativePriority =
        ready && priority::bindings([](size_t rva, const auto& bytes) { return matches(rva, bytes); });
    if (ready) {
        report(Route::funding, funded);
        report(Route::priority, nativePriority);
    }
    loader.log("MBF native priority %s", nativePriority ? "ready" : "disabled. Binding unavailable");
    try {
        grid::set_recipe_reader(read_recipe);
    } catch (...) {
        ready = false;
        loader.log("MBF cannot load installation recipes");
    }
    constexpr Byte assign[]{0x48, 0x8b, 0xc4, 0xf3, 0x0f, 0x11, 0x58, 0x20,
                            0x4c, 0x89, 0x40, 0x18, 0x48, 0x89, 0x50, 0x10};
    categorySearch = ready && nativePriority &&
                     install_chain(host, 0x17a5e0, assign, reinterpret_cast<void*>(&assign_office),
                                   &previousAssignment, "MBF category assignment");
    if (ready && nativePriority)
        report(Route::assignment, categorySearch);
    if (categorySearch)
        grid::set_service_days(service_days);
    loader.log("MBF category maintenance %s",
               categorySearch ? "ready" : "disabled. Check assignment and priority bindings");
    grid::enable_installation(true, ready);
    loader.log("MBF module construction %s", ready ? "ready" : "disabled. Binding or input unavailable");
    loader.log("MBF repair cost %s", hook_bill() ? "ready" : "disabled. Binding unavailable");
}
} // namespace mbf::native
