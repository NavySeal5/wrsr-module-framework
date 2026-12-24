#include "installation_bill.hpp"
#include "native_hook.hpp"
#include "native_section.hpp"
#include <bit>
#include <charconv>
#include <intrin.h>
#include <set>
#include <stdexcept>

namespace mbf::native {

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
void *previousBuild{}, *previousRepair{}, *previousClassify{}, *previousRelease{};
bool ready{};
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
    host->configString(ini, "ModuleInstallation", id, value, sizeof(value), fallback);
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
Byte* resolve(const grid::Installation& t) {
    auto prefix = t.site.asset + "|" + std::to_string(t.type) + "|";
    if (!t.anchor.starts_with(prefix))
        return nullptr;
    unsigned id{};
    auto end = t.anchor.data() + t.anchor.size();
    auto r = std::from_chars(t.anchor.data() + prefix.size(), end, id);
    if (r.ec != std::errc{} || r.ptr == end || *r.ptr != '|')
        return nullptr;
    auto first = get<Address>(world(), 0x11bb8), last = get<Address>(world(), 0x11bc0);
    if (!first || last < first || (last - first) % 8 || (last - first) / 8 >= 1000000 ||
        id >= (last - first) / 8)
        return nullptr;
    auto* b = get<Byte*>(std::bit_cast<Byte*>(first), static_cast<size_t>(id) * 8);
    if (!b || get<unsigned>(b, 0) != id || get<float>(b, 0x604) != 1)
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
    bool applied{};
};
thread_local Request* request{};
// Change only the local class-6 search result for this installation.
Byte classify(Byte* result, Byte* b) {
    const bool match =
        request && request->applied && request->building == b && _ReturnAddress() == host->exeBase + 0x1c209b;
    const auto value = reinterpret_cast<Classify>(previousClassify)(result, b);
    if (match && result) {
        unsigned kind{};
        std::memcpy(&kind, result, sizeof(kind));
        if (kind == 6) {
            constexpr float score = 1.0F;
            std::memcpy(result + 4, &score, sizeof(score));
            host->log("MBF installation requested office search class=6 score=1");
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
// Add the wear cost of installed modules to an ordinary reconstruction bill. The game preview
// calls the same builder each frame, so only the real start writes a log line.
int add_repair_cost(Byte* b, Byte* output, int normal) noexcept {
    try {
        const auto stages = get<Range>(output, 0);
        if (!stages.valid(0x21b8))
            throw std::runtime_error("invalid stages");
        Byte* job{};
        unsigned reconstructions{};
        for (auto at = stages.first; at < stages.end; at += 0x21b8)
            if (get<unsigned>(std::bit_cast<Byte*>(at), 4) == 18) {
                job = std::bit_cast<Byte*>(at);
                ++reconstructions;
            }
        if (reconstructions != 1)
            return normal;
        const auto wear = get<double>(b, 0xec8);
        if (wear == 0)
            return normal;
        auto* def = get<Byte*>(b, 0x318);
        const auto name = get<std::array<char, 64>>(def, 0);
        const std::string asset(name.data(), strnlen(name.data(), name.size()));
        const auto type = get<unsigned>(def, 0x368);
        if (!grid::supports(asset, type))
            return normal;
        const auto m = get<std::array<float, 16>>(b, 0x320);
        const auto cost =
            grid::repair_cost({asset, m[12], m[14]}, type, building_anchor(b, asset, type), wear);
        if (!cost.modules)
            return normal;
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
        std::string line;
        if (output == b + 0x610) {
            char text[96]{};
            std::snprintf(text, sizeof(text), "id=%u wear=%.6g modules=%u workdays=+%.6g",
                          get<unsigned>(b, 0), wear, cost.modules, cost.recipe.days);
            line = text;
            for (const auto& item : cost.recipe.materials) {
                std::snprintf(text, sizeof(text), " %s=+%.6gt", item.name.c_str(), item.tonnes);
                line += text;
            }
        }
        write_bill(job, *merged);
        if (!line.empty())
            host->log("MBF repair cost %s", line.c_str());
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
    auto* pending = request;
    const bool match = pending && !pending->applied && w == world() && b == pending->building && !machines &&
                       output == b + 0x610 && _ReturnAddress() == host->exeBase + 0x1c1b01;
    const int normal = reinterpret_cast<Build>(previousBuild)(w, b, machines, output);
    if (!match) {
        // A module order never gets the repair cost.
        if (machines || w != world() || (pending && pending->building == b))
            return normal;
        return add_repair_cost(b, output, normal);
    }
    try {
        auto* job = firstJob(b);
        if (!job)
            throw std::runtime_error("expected one reconstruction stage");
        write_bill(job, pending->bill);
        pending->applied = true;
        return static_cast<int>(std::ceil(pending->bill.front().required));
    } catch (...) {
        host->log("MBF installation bill rejected. Inspect native job before continuing.");
        return normal;
    }
}
std::unique_ptr<grid::Installation> active_order(Byte* b) {
    auto m = get<std::array<float, 16>>(b, 0x320);
    auto asset = get<std::array<char, 64>>(get<Byte*>(b, 0x318), 0);
    if (!std::isfinite(m[12]) || !std::isfinite(m[14]))
        throw std::runtime_error("invalid position");
    auto ticket =
        grid::installation({std::string(asset.data(), strnlen(asset.data(), asset.size())), m[12], m[14]});
    if (!ticket || ticket->phase != grid::InstallPhase::active || resolve(*ticket) != b)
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
            if (get<Byte>(b, 0x879) && get<int>(w, 0x5e4) > 0) {
                if (auto ticket = active_order(b)) {
                    const auto flags = get<uint16_t>(b, 0x608);
                    Observation observed;
                    const auto state = status(b, ticket->recipe, observed);
                    const bool recorded =
                        current.record(observed.key(b, *ticket), flags, state, observed.bill());
                    host->log("MBF installation release module=%s id=%u flags=%04x funded=%d",
                              ticket->module.c_str(), get<unsigned>(b, 0), unsigned(flags), int(recorded));
                }
            }
        } catch (...) {
            current = {};
            host->log("MBF installation funding unavailable. Require full bill.");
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
                                          grid::transition(*ticket, grid::InstallPhase::complete);
                    const auto id = get<unsigned>(b, 0);
                    host->log("MBF installation native completion verified=%d repair skipped module=%s id=%u "
                              "full=%d funded=%d",
                              int(complete), ticket->module.c_str(), id, int(state == Status::finished),
                              int(paid));
                    for (size_t i = 0; i < observed.count; ++i) {
                        const auto& item = observed.items[i];
                        host->log("MBF installation bill id=%u item=%zu supplied=%.9g required=%.9g", id, i,
                                  item.supplied, item.required);
                    }
                    return;
                }
                host->log("MBF installation bill mismatch module=%s", ticket->module.c_str());
            }
        } catch (...) {
            host->log("MBF installation completion identity unavailable");
        }
    }
    reinterpret_cast<Repair>(previousRepair)(w, b);
}
void start_order(const grid::Installation& ticket, Byte* b) {
    const auto links = get<Range>(b, 0x880);
    auto* def = get<Byte*>(b, 0x318);
    if (get<int>(world(), 0x5e4) <= 0 || !get<Byte>(b, 0xeb2) || !get<Byte>(def, 0xa00) ||
        get<Byte>(b, 0x879) || get<Byte>(b, 0xea8) || !links.valid(8) || links.first != links.end ||
        get<float>(b, 0x604) != 1.0F || request)
        throw std::runtime_error("building busy or maintenance unavailable");
    // Wait for normal simulation. Never change wear for registration.
    const auto wear = get<double>(b, 0xec8);
    if (!std::isfinite(wear) || wear < 0 || wear > 1)
        throw std::runtime_error("invalid building wear");
    if (wear == 0)
        return;
    auto work = get<Address>(world(), 0xc368);
    Request pending{b, {{work, 0, ticket.recipe.days}}};
    for (const auto& item : ticket.recipe.materials) {
        auto resource = reinterpret_cast<Lookup>(host->exeBase + 0x2c6380)(world(), item.name.c_str());
        pending.bill.push_back({resource, 0, item.tonnes});
    }
    if (inspect(pending.bill, work, ticket.recipe, named) != Status::working)
        throw std::runtime_error("resource lookup failed");
    if (!grid::transition(ticket, grid::InstallPhase::active))
        return;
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
        grid::abandon(active);
        host->log("MBF installation start failed. Check native reconstruction state. No module installed.");
        return;
    }
    auto assigned = get<Range>(b, 0x880);
    host->log("MBF installation started id=%u slot=%u module=%s work=%g materials=%zu wear=%.17g offices=%zu",
              get<unsigned>(b, 0), ticket.slot, ticket.module.c_str(), ticket.recipe.days,
              ticket.recipe.materials.size(), get<double>(b, 0xec8), (assigned.end - assigned.first) / 8);
}
// The bill hook alone is enough for the repair cost.
bool hook_bill() {
    return previousBuild ||
           (host->exeBase && host->exeSize == 0xae9000 && host->readablePtr && matches(0x2c6380, lookup) &&
            matches(0xc9690, grow) && matches(0x1c1afc, buildCall) &&
            install_chain(host, 0x1c0a30, builder, reinterpret_cast<void*>(&build), &previousBuild,
                          "MBF installation bill"));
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
void service_installation(uint64_t now) noexcept {
    static uint64_t next{};
    if (!ready || now < next)
        return;
    next = now + 250;
    try {
        for (const auto& ticket : grid::installations()) {
            try {
                auto* b = resolve(ticket);
                if (!b)
                    throw std::runtime_error("building unavailable");
                switch (ticket.phase) {
                case grid::InstallPhase::queued:
                    start_order(ticket, b);
                    break;
                case grid::InstallPhase::active:
                    if (!get<Byte>(b, 0x879) || status(b, ticket.recipe) == Status::other)
                        throw std::runtime_error("native order cancelled or changed");
                    break;
                case grid::InstallPhase::complete:
                    if (get<Byte>(b, 0x879) || get<Byte>(b, 0xea8))
                        break;
                    if (!grid::activate(ticket))
                        break; // A linked consumer can be busy with another building.
                    host->log("MBF installation activation submitted module=%s id=%u slot=%u",
                              ticket.module.c_str(), get<unsigned>(b, 0), ticket.slot);
                    break;
                }
            } catch (const std::exception& e) {
                grid::abandon(ticket);
                host->log("MBF installation stopped module=%s. %s", ticket.module.c_str(), e.what());
            }
        }
    } catch (...) {
        host->log("MBF installation unavailable");
    }
}
void start_installation(const TsmHost& loader, bool input) noexcept {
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
            matches(0x1c2096, classifyCall) &&
            install_chain(host, 0x216300, classifier, reinterpret_cast<void*>(&classify), &previousClassify,
                          "MBF installation office search") &&
            install_chain(host, 0x1c0880, reset, reinterpret_cast<void*>(&repair), &previousRepair,
                          "MBF installation completion") &&
            install_chain(host, 0x1c0a30, builder, reinterpret_cast<void*>(&build), &previousBuild,
                          "MBF installation bill");
    const bool funded = ready && matches(0x171dc3, funding) && matches(0x17475b, work) &&
                        matches(0x174792, done) && matches(0x9514fc, threshold) &&
                        matches(0x174a51, releaseCall) && matches(0x179f71, clear) &&
                        matches(0x174b43, finishCall) &&
                        install_chain(host, 0x179d70, release, reinterpret_cast<void*>(&release_order),
                                      &previousRelease, "MBF installation funding");
    loader.log("MBF installation funding %s", funded ? "ready" : "unavailable. Require full bill.");
    try {
        grid::set_recipe_reader(read_recipe);
    } catch (...) {
        ready = false;
        loader.log("MBF cannot load installation recipes");
    }
    grid::enable_installation(true, ready);
    loader.log("MBF module construction %s", ready ? "ready" : "disabled. Binding or input unavailable");
    loader.log("MBF repair cost %s", hook_bill() ? "ready" : "disabled. Binding unavailable");
}
} // namespace mbf::native
