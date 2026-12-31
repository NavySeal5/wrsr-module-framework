#include "native_transformer.hpp"
#include "connection_orders.hpp"
#include "inventory_events.hpp"
#include "mirrored_asset.hpp"
#include "port_manifest.hpp"
#include "resource_requests.hpp"
#include "terrain_import.hpp"
#include <tesmio_api.h>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "local_input.hpp"
#include <algorithm>
#include <bit>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <windows.h>

#include "native_status.hpp"

namespace mbf::native {
Byte* tracked_building(std::string_view);
std::string building_anchor(const Byte*, std::string_view, uint32_t);
uintptr_t removal_building(const grid::Site&, uint32_t, std::string_view);
namespace {
using namespace ports;
using Address = uintptr_t;
const TsmHost* loader{};
// Load each building file once. The item and folder select the asset, never a path from JSON.
std::map<std::string, std::optional<Building>, std::less<>> definitions;
std::mutex files;
// A mirrored asset has no folder. It uses the file of its base asset.
const Building* find_definition(std::string_view name) {
    const auto base = base_asset(name);
    if (!loader || !workshop_asset(base))
        return nullptr;
    std::lock_guard lock(files);
    auto [it, inserted] = definitions.try_emplace(std::string(name));
    if (inserted) {
        try {
            if (is_mirrored(name)) {
                const auto original = definitions.find(base);
                if (original != definitions.end() && original->second)
                    return &it->second.emplace(mirrored(*original->second));
            }
            namespace fs = std::filesystem;
            for (auto& root : local::item_roots()) {
                auto folder = root / std::string(base);
                if (!fs::exists(folder / "building.ini"))
                    continue;
                auto file = folder / "mbf.building.jsonc";
                if (!fs::exists(file))
                    break;
                local::local_path(folder / "building.ini");
                auto safe = local::local_path(file);
                auto parsed = read_building(local::utf8(safe), local::read_input(safe));
                const auto& building =
                    it->second.emplace(is_mirrored(name) ? mirrored(std::move(parsed)) : std::move(parsed));
                loader->log("MBF power definition %s spots=%zu slots=%u", it->first.c_str(),
                            building.spots.size(), building.moduleSlots);
                break;
            }
        } catch (const std::exception& e) {
            loader->log("MBF power definition rejected %s %s", it->first.c_str(), e.what());
        }
    }
    return it->second ? &*it->second : nullptr;
}
struct Range {
    Address first, end, limit;
    unsigned count(size_t stride) const {
        if (!first && !end && !limit)
            return 0;
        if (!first || first > end || end > limit || (end - first) % stride || (limit - first) % stride ||
            (limit - first) / stride >= none || first % 4 ||
            (end != first && !loader->readablePtr(std::bit_cast<const void*>(first), end - first)))
            throw std::runtime_error("invalid port storage");
        return static_cast<unsigned>((end - first) / stride);
    }
};
struct Port {
    unsigned kind;
    Byte input, output, pad[2];
    Point first, second;
    Address internal, segment, node;
    Byte flags[4];
    float height;
    Byte enabled, reserved[7];
    Range points;
};
static_assert(sizeof(Port) == 0x60 && sizeof(Point) == 12 && sizeof(Range) == 24);
template <class T> T read(const Byte* b, size_t offset) {
    if (!b || !loader->readablePtr(b + offset, sizeof(T)))
        throw std::runtime_error("unreadable field");
    T out{};
    std::memcpy(&out, b + offset, sizeof(T));
    return out;
}
struct Snapshot {
    std::string anchor;
    unsigned type;
    Slots slots;
    Matrix matrix{};
    std::vector<Point> live;     // Port point of each used spot.
    std::vector<MovePlan> moves; // Plan to remove each used spot.
    bool operator==(const Snapshot&) const = default;
};
void port_event(const grid::Site& site, const Snapshot& snap, std::string_view spot, unsigned kind,
                uint32_t event) {
    auto e = signals::site(site, snap.anchor, 0, snap.type);
    signals::copy(e.moduleId, types[kind].id);
    signals::copy(e.portId, spot);
    signals::emit(e, event);
    signals::changed(e);
}
struct Entry {
    Snapshot snapshot;
    uint64_t revision;
    Layout layout;
    bool error{};
    std::vector<Point> world, ground; // Marker points of the spots.
    const wchar_t* refusal{};         // Why a construction office cannot work here.
    std::vector<grid::Queued> queue;  // The orders of the building at the last view.
    Projection projected;             // The spots and cells after the connection orders.
    bool paid{};                      // A change needed a construction order at the last view.
};
struct Request {
    grid::Site site;
    uint64_t revision;
    unsigned slot;
    unsigned type;
    unsigned spot;
    bool add;
    std::vector<Waiting> copies;
};
std::mutex guard;
std::map<grid::Site, Entry> entries;
std::optional<Request> pending;
uint64_t revision{};
bool ready{};
// Player settings of the construction costs. Read one time.
std::array<std::optional<grid::Recipe>, typeCount> settings;
grid::Recipe cost(const Building& definition, unsigned type) {
    return connections::resolve_cost(type, definition.typeCosts[type], definition.defaultCost,
                                     settings[type]);
}
// The 'Default' key of the section does not apply to connection modules.
void read_settings(const TsmHost& host) {
    settings = {};
    if (!host.configString)
        return;
    for (unsigned type = 0; type < typeCount; ++type) {
        char value[512]{};
        host.configString("plugins\\ModularFramework.ini", "ModuleInstallation", types[type].id, value,
                          sizeof(value), "");
        value[sizeof(value) - 1] = 0;
        if (!*value)
            continue;
        try {
            settings[type] = connections::setting_cost(value);
            host.log("MBF connection cost %s=%s", types[type].id, value);
        } catch (const std::exception&) {
            host.log("MBF invalid connection cost %s='%s', using the built-in default", types[type].id,
                     value);
        }
    }
}
const std::vector<Point>& contacts(const Spot& spot, unsigned type) {
    static const std::vector<Point> empty;
    return type < spot.contacts.size() ? spot.contacts[type] : empty;
}
const char* direction_name(unsigned type) {
    return !types[type].output ? "input" : !types[type].input ? "output" : "both";
}
struct Network {
    std::vector<PortLink> ports;
    std::vector<Address> nodes; // Index data of the node vectors of each wired port.
};
// Plain copy of the port and node fields. An unreadable node gives no links.
Network network(const Byte* b) {
    auto list = read<Range>(b, 0xa10);
    const auto count = list.count(sizeof(Port));
    Network out;
    out.ports.resize(count);
    out.nodes.resize(count);
    for (unsigned i = 0; i < count; ++i) {
        const auto p = read<Port>(std::bit_cast<const Byte*>(list.first), i * sizeof(Port));
        auto& port = out.ports[i];
        port = {p.kind, p.flags[0], p.internal, p.segment, p.node};
        port.segmentReadable =
            p.segment && loader->readablePtr(std::bit_cast<const void*>(p.segment), sizeof(Address) * 6);
        if (!p.node)
            continue;
        try {
            const auto* node = std::bit_cast<const Byte*>(p.node);
            const auto buildings = read<Range>(node, 0x70), indices = read<Range>(node, 0x88),
                       pairs = read<Range>(node, 0xa0);
            const auto n = buildings.count(sizeof(Address));
            if (n > nodeLimit || indices.count(4) != n || pairs.count(4) != n)
                continue;
            std::vector<NodeLink> links(n);
            for (unsigned k = 0; k < n; ++k)
                links[k] = {read<Address>(std::bit_cast<const Byte*>(buildings.first), k * sizeof(Address)),
                            read<int32_t>(std::bit_cast<const Byte*>(indices.first), k * size_t{4}),
                            read<int32_t>(std::bit_cast<const Byte*>(pairs.first), k * size_t{4})};
            port.links = std::move(links);
            out.nodes[i] = indices.first;
        } catch (const std::exception&) {
        }
    }
    return out;
}
struct Tool {
    Address object{}, building{};
};
// The connection tool keeps a building pointer and port data while it is open.
Tool connection_tool() {
    Tool out;
    out.object = read<Address>(loader->exeBase, 0xa2e8d0);
    if (out.object && loader->readablePtr(std::bit_cast<const void*>(out.object + 0x350), sizeof(Address)))
        out.building = read<Address>(std::bit_cast<const Byte*>(out.object), 0x350);
    return out;
}
void log_tool(const Byte* b) {
    const auto tool = connection_tool();
    loader->log("MBF transformer test move refused: line tool=%p field=%p building=%p",
                std::bit_cast<void*>(tool.object), std::bit_cast<void*>(tool.building), b);
}
// 'working' permits a construction job of an order. Ports do not change then.
Snapshot inspect_ports(const Byte* b, unsigned type, std::string_view expectedAsset,
                       const Building& definition, bool working) {
    const auto* def = read<const Byte*>(b, 0x318);
    auto name = read<std::array<char, 64>>(def, 0);
    if (std::string_view(name.data(), strnlen(name.data(), name.size())) != expectedAsset ||
        read<unsigned>(def, 0x368) != type || read<float>(b, 0x604) != 1 ||
        (!working && (read<Byte>(b, 0xea8) || read<Byte>(b, 0x879))))
        throw std::runtime_error("unexpected building or work in progress");
    auto source = read<Range>(def, 0x300);
    auto base = source.count(sizeof(Port));
    auto list = read<Range>(b, 0xa10);
    auto count = list.count(sizeof(Port));
    if (count < base || count - base > definition.spots.size() || count - base > definition.moduleSlots ||
        list.first % 8)
        throw std::runtime_error("unexpected port count");
    auto matrix = read<Matrix>(b, 0x320);
    Snapshot out{building_anchor(b, expectedAsset, type), type, definition.slots(base), matrix};
    out.live.resize(definition.spots.size());
    out.moves.resize(definition.spots.size());
    for (unsigned i = 0; i < count; ++i) {
        auto p = read<Port>(std::bit_cast<const Byte*>(list.first), i * sizeof(Port));
        if (i < base) {
            auto original = read<Port>(std::bit_cast<const Byte*>(source.first), i * sizeof(Port));
            if (p.kind != original.kind)
                throw std::runtime_error("native port order changed");
            out.slots.sealed |= forbids_added_ports(original.kind);
            for (const auto& known : types)
                if (known.kind == p.kind)
                    for (auto& spot : definition.spots)
                        if (matches(matrix, spot.position, p.first,
                                    known.keepsHeight && keeps_height(spot.accepts)))
                            throw std::runtime_error("spot overlaps a permanent connection");
            continue;
        }
        const auto kind = find_type(p.kind, p.input, p.output);
        if (kind == none)
            throw std::runtime_error("unknown port type");
        const bool height = types[kind].keepsHeight;
        size_t slot = 0;
        while (slot < definition.spots.size() &&
               !(has(definition.spots[slot].accepts, kind) &&
                 matches(matrix, definition.spots[slot].position, p.first, height)))
            ++slot;
        if (slot == definition.spots.size())
            throw std::runtime_error("unknown connection spot");
        const auto& spot = definition.spots[slot];
        const auto& points = contacts(spot, kind);
        if (out.slots.index[slot] != none || p.internal ||
            !matches(matrix, spot.direction, p.second, height) ||
            p.points.count(sizeof(Point)) != points.size())
            throw std::runtime_error("unknown connection port");
        for (size_t j = 0; j < points.size(); ++j)
            if (!matches(matrix, points[j],
                         read<Point>(std::bit_cast<const Byte*>(p.points.first), j * sizeof(Point)), height))
                throw std::runtime_error("unexpected attachment point");
        out.slots.index[slot] = i;
        out.slots.typeCode[slot] = kind + 1;
        out.slots.occupied[slot] = p.segment || p.node;
        out.live[slot] = p.first;
    }
    if (!out.slots.valid())
        throw std::runtime_error("port conflicts with configured connection spots");
    return out;
}
Snapshot inspect(const Byte* b, unsigned type, std::string_view expectedAsset, const Building& definition,
                 bool working = false) {
    auto out = inspect_ports(b, type, expectedAsset, definition, working);
    const auto net = network(b);
    const bool busy = connection_tool().building == std::bit_cast<Address>(b);
    out.slots.toolBusy = busy;
    for (size_t p = 0; p < definition.spots.size(); ++p)
        if (out.slots.index[p] != none)
            out.moves[p] = plan_move(net.ports, std::bit_cast<Address>(b), out.slots.index[p], type, busy);
    return out;
}
// Start() already checks the executable SHA-256. Also reject patched entry points.
bool bindings() {
    auto* base = loader->exeBase;
    const auto match = [&](size_t offset, const char* bytes) {
        return std::memcmp(base + offset, bytes, 12) == 0;
    };
    auto engine = GetModuleHandleW(L"C3DDLL64.dll");
    if (!engine)
        return false;
    const auto imports = std::array{
        std::pair{terrain::slot, "?CollisionTerrainHeightOverPoint@C3D_TERRAIN@@QEAAMVC3DVECTOR3@@@Z"},
        std::pair{0x8b1688U, "?C3DVec3TransformCoord@@YAPEAVC3DVECTOR3@@PEAV1@PEBV1@PEBVC3DMATRIX@@@Z"},
        std::pair{0x8b1860U, "?GetMatrix@C3D_NODE@@QEAA?AVC3DMATRIX@@XZ"}};
    for (auto [offset, name] : imports) {
        MEMORY_BASIC_INFORMATION page{};
        auto* target = read<void*>(base, offset);
        auto expected = reinterpret_cast<Address>(GetProcAddress(engine, name));
        auto generator = GetModuleHandleW(L"AdvancedMapGenerator.dll");
        const auto check = [&](Address address, auto& value) {
            MEMORY_BASIC_INFORMATION region{};
            const auto* source = std::bit_cast<const void*>(address);
            if (!VirtualQuery(source, &region, sizeof(region)) || region.Type != MEM_IMAGE ||
                region.AllocationBase != generator || region.State != MEM_COMMIT ||
                region.RegionSize - (address - reinterpret_cast<Address>(region.BaseAddress)) <
                    sizeof(value) ||
                !loader->readablePtr(source, sizeof(value)))
                return false;
            std::memcpy(&value, source, sizeof(value));
            return true;
        };
        if (!VirtualQuery(target, &page, sizeof(page)) || page.Type != MEM_IMAGE ||
            page.AllocationBase != (reinterpret_cast<Address>(target) == expected ? engine : generator) ||
            !terrain::verified(offset, reinterpret_cast<Address>(target),
                               reinterpret_cast<Address>(generator), expected, check) ||
            !(page.Protect &
              (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))) {
            loader->log("MBF transformer test rejected import %X target=%p", offset, target);
            return false;
        }
        if (page.AllocationBase != engine)
            loader->log(
                "MBF transformer test terrain chain AdvancedMapGenerator.dll at %p -> C3DDLL64.dll at %p",
                target, GetProcAddress(engine, name));
    }
    return match(0xc8d70, "\x40\x57\x48\x83\xec\x30\x48\xc7\x44\x24\x20\xfe") &&
           match(0x139ca0, "\x48\x89\x5c\x24\x08\x48\x89\x6c\x24\x10\x48\x89") &&
           match(0x21c580, "\x48\x89\x4c\x24\x08\x57\x48\x83\xec\x30\x48\xc7") &&
           match(0x3daff0, "\x40\x53\x48\x83\xec\x20\x8b\x02\x48\x8b\xd9\x89");
}
void append(Byte* b, const Spot& spot, unsigned type) {
    auto* base = loader->exeBase;
    auto* terrain = read<Byte*>(read<Byte*>(base, 0x9ddc88), 0xf78);
    if (!terrain || !loader->readablePtr(terrain, 0x89c))
        throw std::runtime_error("terrain unavailable");
    auto points = contacts(spot, type);
    // This temporary borrows local points. The game copies them into its own storage.
    Port p{};
    p.kind = types[type].kind;
    p.input = types[type].input;
    p.output = types[type].output;
    p.first = spot.position;
    p.second = spot.direction;
    auto first = points.empty() ? Address{} : reinterpret_cast<Address>(points.data());
    auto end = first + points.size() * sizeof(Point);
    p.points = {first, end, end};
    alignas(16) Matrix m{};
    read<Matrix* (*)(Byte*, Matrix*)>(base, 0x8b1860)(b + 0x320, &m);
    reinterpret_cast<void (*)(Port*, const Matrix*)>(base + 0x139ca0)(&p, &m);
    p.enabled = 1;
    p.height =
        p.first.y - read<float (*)(Byte*, const Point*)>(base, mbf::native::terrain::slot)(terrain, &p.first);
    const bool height = types[type].keepsHeight;
    if (!std::isfinite(p.height) || !matches(m, spot.position, p.first, height) ||
        !matches(m, spot.direction, p.second, height))
        throw std::runtime_error("invalid transformed port");
    for (unsigned j = 0; j < points.size(); ++j)
        if (!matches(m, contacts(spot, type)[j], points[j], height))
            throw std::runtime_error("invalid transformed attachment point");
    reinterpret_cast<void (*)(Byte*, const Port*)>(base + 0xc8d70)(b + 0xa10, &p);
}
// The caller checked the plan against the live building.
void remove_port(Byte* b, const Slots& slots, unsigned spot, const MovePlan& plan) {
    auto* base = loader->exeBase;
    auto* list = b + 0xa10;
    auto* data = read<Byte*>(list, 0);
    const size_t last = slots.size() - 1;
    const auto gap = slots.index[spot];
    if (gap != last) {
        // The game uses the port index in the node. Find the entry before any write.
        int32_t* index = nullptr;
        if (plan.entry != none) {
            const auto net = network(b);
            MEMORY_BASIC_INFORMATION page{};
            index = std::bit_cast<int32_t*>(net.nodes.at(last) + plan.entry * size_t{4});
            if (!VirtualQuery(index, &page, sizeof(page)) || page.State != MEM_COMMIT ||
                !(page.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE)) ||
                *index != static_cast<int32_t>(last))
                throw std::runtime_error("node index not writable");
        }
        // The copy includes the network references and the attachment points.
        reinterpret_cast<Byte* (*)(Byte*, const Byte*)>(base + 0x3daff0)(data + sizeof(Port) * gap,
                                                                         data + sizeof(Port) * last);
        if (index) {
            *index = static_cast<int32_t>(gap);
            loader->log("MBF transformer test moved spot=%u old=%zu new=%u", slots.tail() + 1, last, gap);
        }
    }
    reinterpret_cast<void (*)(Byte*, size_t)>(base + 0x21c580)(list, last);
}
std::wstring point_name(unsigned p) {
    return L"spot " + std::to_wstring(p + 1);
}
struct FamilyText {
    const wchar_t* hint;
    char color;
    const char* pixels; // 12 x 10. '#' takes the family color.
};
// Same order as Family.
constexpr std::array<FamilyText, 8> families{{
    {L"Use the power line tool to check the port.", '6',
     "....####...."
     "...####....."
     "..####......"
     ".#####......"
     ".##########."
     "......####.."
     ".....####..."
     "....####...."
     "...####....."
     "..###......."},
    {L"Use the heating pipe tool to check the port.", '5',
     "............"
     ".##.##.##.#."
     ".##.##.##.#."
     ".##########."
     ".##.##.##.#."
     ".##.##.##.#."
     ".##########."
     ".##.##.##.#."
     ".##.##.##.#."
     "..#......#.."},
    {L"Use the steam pipe tool to check the port.", '2',
     "...##......."
     "..####..##.."
     "..####.####."
     "...##..####."
     ".##.....##.."
     "####..##...."
     "####.####..."
     ".##..####..."
     "......##...."
     "..########.."},
    {L"Use the water pipe tool to check the port.", '8',
     ".....##....."
     ".....##....."
     "....####...."
     "...######..."
     "..########.."
     ".##########."
     ".##########."
     ".##########."
     "..########.."
     "....####...."},
    {L"Use the sewage pipe tool to check the port.", '9',
     "############"
     "............"
     "..##....##.."
     "............"
     ".....##....."
     "....####...."
     "...######..."
     "...######..."
     "....####...."
     "############"},
    {L"Use the dry bulk conveyor tool to check the port.", '1',
     "............"
     "............"
     ".....##....."
     "....####...."
     "....####...."
     "...######..."
     "..########.."
     ".##########."
     "############"
     "############"},
    {L"Use the conveyor tool to check the port.", '7',
     "............"
     ".....###...."
     ".....###...."
     "............"
     ".##########."
     "############"
     "#..##..##..#"
     ".##########."
     ".##......##."
     ".##......##."},
    {L"Use the fluid pipe tool to check the port.", '0',
     "............"
     "##........##"
     "############"
     "############"
     "############"
     "############"
     "##........##"
     "##........##"
     "##........##"
     "............"},
}};
std::string icon_pixels(unsigned type) {
    const auto& family = families[static_cast<size_t>(types[type].family)];
    // The HV icon is yellow. The MV icon is cyan.
    const char color = type == 0 ? '8' : family.color;
    std::string pixels = family.pixels;
    std::replace(pixels.begin(), pixels.end(), '#', color);
    return pixels;
}
grid::Part connection_part(unsigned type) {
    grid::Part p{};
    const auto& t = types[type];
    const auto& family = families[static_cast<size_t>(t.family)];
    p.id = t.id;
    p.name = t.label;
    p.cost = {L"No materials needed.", L"Immediate installation."};
    std::wstring effect = type == 0   ? L"Add one medium voltage output."
                          : type == 1 ? L"Add one high voltage input."
                                      : L"";
    if (effect.empty()) {
        std::wstring name = t.label;
        name.front() = static_cast<wchar_t>(name.front() - L'A' + L'a');
        effect = L"Add one " + name + L".";
    }
    p.effects = {effect, family.hint};
    p.pixels = icon_pixels(type);
    return p;
}
bool connection_cost(grid::Part& p, const Building& definition, unsigned type) {
    auto recipe = cost(definition, type);
    if (!construction_requested() || recipe.days <= 0)
        return false;
    p.requirements = resources::describe(recipe);
    p.recipe = std::move(recipe);
    return true;
}
// 'spot' is the spot of an installed module. A free cell uses 'none'.
grid::Part part(unsigned type, const Snapshot& snapshot, unsigned spot, const Building& definition,
                const wchar_t* refusal, bool ordered) {
    auto p = connection_part(type);
    const auto& slots = snapshot.slots;
    const bool installed = spot != none;
    const auto automatic = installed ? none : slots.target(type);
    if (installed) {
        const auto removal = slots.removal(spot, snapshot.moves[spot].why);
        p.available = removal.block == Block::none;
        p.details = L"Installed at " + point_name(spot) + L".";
        switch (removal.block) {
        case Block::wired:
            p.reason = L"Disconnect " + point_name(spot) + L" first.";
            break;
        case Block::stuck:
            p.reason = L"Disconnect " + point_name(removal.spot) + L" first.";
            p.details += L" The line at " + point_name(removal.spot) + L" cannot move.";
            break;
        case Block::tool:
            p.reason = L"Close the line tool first.";
            break;
        default:
            p.reason = L"Remove " + point_name(spot) + L".";
        }
        if (!p.available)
            p.details += L" " + p.reason;
    } else {
        const bool paid = connection_cost(p, definition, type);
        const bool unknown = paid && resources::has_unknown(p.recipe);
        // A free connection cannot join a queue.
        const bool wait = ordered && !paid;
        p.available = automatic != none && !(paid && refusal) && !unknown && !wait;
        if (slots.toolBusy) {
            p.reason = L"Close the line tool first.";
            p.details = p.reason;
        } else if (slots.sealed) {
            p.reason = L"Cableway buildings cannot use added connections.";
            p.details = p.reason;
            p.effects = {L"Installation is not possible.", L""};
        } else if (automatic == none) {
            p.reason = L"No suitable spot";
            p.details = L"No free spot accepts this type.";
            p.effects = {L"No free connection point.", L""};
        } else if (paid && refusal) {
            p.reason = refusal;
            p.details = refusal;
        } else if (unknown) {
            p.reason = L"Unknown material";
            p.details = L"The game does not know a material of the bill.";
        } else if (wait) {
            p.reason = L"Wait for the queue";
            p.details = L"A free connection cannot join the queue.";
        } else {
            p.details = spot_overlay_available()
                            ? std::wstring(L"Select the spot in the game view after Install.")
                            : L"The automatic order uses " + point_name(automatic) + L".";
            p.dependency = L"Free slot and free spot";
        }
    }
    return p;
}
// The verified add path. 'writing' stays set if a failure occurs after the write starts.
std::optional<Snapshot> append_verified(Byte* b, const Snapshot& before, std::string_view asset,
                                        const Building& definition, unsigned spot, unsigned type,
                                        bool& writing, const grid::Installation* order = nullptr) {
    if (!bindings())
        throw std::runtime_error("connection bindings changed");
    const auto current = inspect(b, before.type, asset, definition);
    if (current.slots.toolBusy)
        return std::nullopt;
    if (current != before || !before.slots.can_add(spot, type))
        throw std::runtime_error("building or cable state changed");
    const auto expected = before.slots.added(spot, type);
    loader->log("MBF transformer test add module=%s building=%u ports=%u point=%u id=%s type=%s kind=%u "
                "direction=%s",
                types[type].id, read<unsigned>(b, 0), before.slots.size(), spot + 1,
                definition.spots[spot].id.c_str(), types[type].name.data(), types[type].kind,
                direction_name(type));
    // Keep a paid order until all checks pass. Never repeat a write that has started.
    if (connection_tool().building == std::bit_cast<Address>(b) ||
        (order && !connections::abandon(*order, true)))
        return std::nullopt;
    writing = true;
    append(b, definition.spots[spot], type);
    auto after = inspect(b, before.type, asset, definition);
    if (after.slots != expected)
        throw std::runtime_error("port verification failed");
    loader->log("MBF transformer test verified module=%s building=%u ports=%u type=%s kind=%u direction=%s",
                types[type].id, read<unsigned>(b, 0), expected.size(), types[type].name.data(),
                types[type].kind, direction_name(type));
    return after;
}
// Copied points for the game view. MV and HV ports are on the terrain, as append() does it.
void marker_points(Entry& e, const Building& definition) {
    e.world.clear();
    e.ground.clear();
    if (!spot_overlay_available())
        return;
    auto* base = loader->exeBase;
    auto* terrain = read<Byte*>(read<Byte*>(base, 0x9ddc88), 0xf78);
    for (size_t p = 0; p < definition.spots.size(); ++p) {
        const bool used = e.snapshot.slots.index[p] != none;
        const auto world =
            used ? e.snapshot.live[p] : transform(e.snapshot.matrix, definition.spots[p].position);
        auto ground = world;
        if (!used && (has(definition.spots[p].accepts, 0) || has(definition.spots[p].accepts, 1)) &&
            terrain && loader->readablePtr(terrain, 0x89c))
            ground.y =
                read<float (*)(Byte*, const Point*)>(base, mbf::native::terrain::slot)(terrain, &world);
        e.world.push_back(world);
        e.ground.push_back(ground);
    }
}
// Only use a key from the current scan. Check the live building and its anchor.
void collect_ports(PortManifest& manifest, const grid::Site& site, const std::string& anchor) {
    auto orders = connections::queued(site);
    std::erase_if(orders, [&](const auto& order) { return order.anchor != anchor; });
    const auto* definition = find_definition(site.asset);
    if (!definition) {
        if (!orders.empty())
            throw std::runtime_error("connection order without a building definition");
        return;
    }
    const auto* b = tracked_building(anchor);
    if (!b || read<float>(b, 0x604) != 1)
        throw std::runtime_error("connection building unavailable");
    const auto* def = read<const Byte*>(b, 0x318);
    const auto type = read<uint32_t>(def, 0x368);
    const auto name = read<std::array<char, 64>>(def, 0);
    if (site.asset != std::string_view(name.data(), strnlen(name.data(), name.size())) ||
        building_anchor(b, site.asset, type) != anchor)
        throw std::runtime_error("connection building changed during the scan");
    if (orders.empty() &&
        read<Range>(b, 0xa10).count(sizeof(Port)) == read<Range>(def, 0x300).count(sizeof(Port)))
        return;
    for (const auto& order : orders)
        if (order.type != type)
            throw std::runtime_error("connection order building type changed");
    const auto snapshot = inspect_ports(b, type, site.asset, *definition, true);
    const auto& ports = snapshot.slots;
    if (std::find(ports.occupied.begin(), ports.occupied.end(), true) != ports.occupied.end()) {
        const auto net = network(b);
        for (size_t i = ports.base; i < net.ports.size(); ++i) {
            const auto& port = net.ports[i];
            if (port.wired() && (!port.segmentReadable || !port.links ||
                                 std::none_of(port.links->begin(), port.links->end(), [&](const auto& link) {
                                     return link.building == std::bit_cast<Address>(b) &&
                                            link.index == static_cast<int32_t>(i);
                                 })))
                throw std::runtime_error("invalid network link on a saved connection");
        }
    }
    manifest.add(anchor, *definition, ports, orders);
}
PortManifest port_manifest(const grid::Anchors& live, const grid::Others& others) {
    std::lock_guard lock(guard);
    PortManifest manifest;
    for (const auto& [site, anchor] : live)
        collect_ports(manifest, site, anchor);
    for (const auto& [anchor, site] : others)
        collect_ports(manifest, site, anchor);
    return manifest;
}
} // namespace
std::string capture_ports(const grid::Anchors& live, const grid::Others& others) {
    return port_manifest(live, others).encode();
}
void restore_ports(std::string_view saved, const grid::Anchors& live, const grid::Others& others) {
    port_manifest(live, others).verify(saved);
}
void cache_buildings(std::map<std::string, ports::Building>&& buildings) {
    std::lock_guard lock(files);
    for (auto& [asset, building] : buildings)
        definitions.try_emplace(asset, std::move(building));
}
void add_connections(grid::Library& library, const std::string& asset, const ports::Building& building) {
    constexpr std::array<const wchar_t*, families.size()> labels{
        L"Power connections",  L"Heating connections",  L"Steam connections",    L"Water connections",
        L"Sewage connections", L"Dry bulk connections", L"Conveyor connections", L"Fluid connections"};
    for (unsigned type = 0; type < ports::typeCount; ++type) {
        const auto& t = ports::types[type];
        const auto count = std::ranges::count_if(
            building.spots, [type](const auto& spot) { return ports::has(spot.accepts, type); });
        if (!count)
            continue;
        auto& module = library[t.id];
        const auto family = static_cast<unsigned>(t.family);
        module.category = connectionCategory;
        module.categoryName = L"Connections";
        module.subgroup = labels[family];
        module.name = t.label;
        module.slots = 1;
        auto p = connection_part(type);
        // The second line gives instructions for the placement tool in the installer.
        p.effects[1].clear();
        p.dependency = L"Compatible connection point";
        if (!connection_cost(p, building, type))
            p.cost = {L"Immediate installation. No cost.", L""};
        else if (resources::has_unknown(p.recipe))
            p.reason = L"Unknown material";
        module.buildings[asset] = {L"Connections", building.moduleSlots,
                                   std::min(building.moduleSlots, static_cast<unsigned>(count)),
                                   std::move(p)};
    }
}
void append_connections(grid::Library& library) {
    std::scoped_lock lock(guard, files);
    if (!ready)
        return;
    for (const auto& [asset, building] : definitions)
        if (building && !is_mirrored(asset))
            add_connections(library, asset, *building);
}
bool supports_connections(std::string_view name) noexcept {
    try {
        return find_definition(name) != nullptr;
    } catch (...) {
        return false;
    }
}
void start_connections(const TsmHost& host, bool input) {
    loader = &host;
    try {
        read_settings(host);
        ready = input && bindings();
    } catch (...) {
        ready = false;
    }
    if (input)
        report(Route::connections, ready);
    if (ready)
        start_spot_overlay(host);
    host.log("MBF transformer test %s",
             ready ? "ready" : "disabled: check input, inventory hooks and bindings");
}
void reset_connections() noexcept {
    cancel_spot_overlay();
    std::lock_guard lock(guard);
    pending.reset();
    entries.clear();
}
std::shared_ptr<const grid::View> connection_view(const grid::Site& site, uint32_t type, const Byte* b) {
    auto v = std::make_shared<grid::View>();
    v->site = site;
    v->connection = true;
    const auto* definition = find_definition(site.asset);
    std::lock_guard lock(guard);
    v->blocked = true;
    v->reason = grid::Block::unavailable;
    if (!ready || !definition || !grid::usable())
        return v;
    v->reason = grid::Block::building;
    try {
        std::vector<grid::Installation> orders;
        auto queue = grid::queue(site, &orders);
        const bool ordered = !queue.empty();
        auto snapshot = inspect(b, type, site.asset, *definition, ordered);
        auto& e = entries[site];
        if (e.snapshot != snapshot || e.error) {
            if (e.snapshot.anchor != snapshot.anchor || e.snapshot.slots.index != snapshot.slots.index ||
                e.snapshot.slots.typeCode != snapshot.slots.typeCode)
                e.layout = Layout::restore(snapshot.slots);
            if (signals::listening() && !e.error && e.snapshot.anchor == snapshot.anchor &&
                e.snapshot.slots.typeCode == snapshot.slots.typeCode) {
                for (size_t i = 0; i < definition->spots.size(); ++i) {
                    auto code = snapshot.slots.typeCode[i];
                    if (code && snapshot.slots.occupied[i] != e.snapshot.slots.occupied[i])
                        port_event(site, snapshot, definition->spots[i].id, code - 1,
                                   snapshot.slots.occupied[i] ? MBF_EVENT_PORT_CONNECTED
                                                              : MBF_EVENT_PORT_DISCONNECTED);
                }
            }
            e.snapshot = snapshot;
            e.revision = ++revision;
            e.error = false;
            e.world.clear();
            for (const auto& move : snapshot.moves)
                if (move.why == Move::tool_busy) {
                    log_tool(b);
                    break;
                }
        }
        if (e.world.empty())
            marker_points(e, *definition);
        // An open dialog can show the old cost.
        if (const bool paid = construction_requested(); e.paid != paid) {
            e.paid = paid;
            e.revision = ++revision;
        }
        e.refusal = e.paid ? construction_refusal(b) : nullptr;
        e.projected = project(snapshot.slots, e.layout, waiting(orders, *definition));
        for (auto& entry : queue) {
            entry.slot = -1;
            entry.slots = 1;
            if (!entry.connection)
                continue;
            for (size_t i = 0; i < orders.size(); ++i) {
                if (orders[i].generation != entry.generation)
                    continue;
                if (const auto cell = e.projected.cells[i]; cell != none)
                    entry.slot = static_cast<int>(cell);
                for (unsigned t = 0; t < typeCount; ++t)
                    if (orders[i].module == types[t].id)
                        entry.pixels = icon_pixels(t);
                break;
            }
        }
        // A phase change does not close an open dialog.
        if (!std::equal(e.queue.begin(), e.queue.end(), queue.begin(), queue.end(),
                        [](const grid::Queued& a, const grid::Queued& b) {
                            return a.generation == b.generation && a.connection == b.connection &&
                                   a.slot == b.slot && a.previous == b.previous;
                        })) {
            e.queue = queue;
            e.revision = ++revision;
        }
        v->revision = e.revision;
        v->pending = pending.has_value();
        v->queue = std::move(queue);
        v->blocked = false;
        v->reason = grid::Block::none;
        uint32_t accepted = 0;
        for (auto rule : snapshot.slots.profile)
            accepted |= static_cast<uint32_t>(rule);
        const bool general = (accepted & ~static_cast<uint32_t>(Access::shared)) != 0;
        grid::Group group{general ? L"Connections" : L"Transformers", {}, connectionCategory};
        // The longer connection names need two columns.
        const unsigned columns = general ? 2 : 3;
        for (unsigned i = 0; i < definition->spots.size(); ++i) {
            auto code = snapshot.slots.typeCode[i];
            auto rule = snapshot.slots.profile[i];
            if (i % columns == 0)
                v->spotStatus.emplace_back();
            auto& line = v->spotStatus.back();
            if (i % columns)
                line += L"    ";
            line += std::to_wstring(i + 1) + L" ";
            if (!code) {
                const auto mask = static_cast<uint32_t>(rule);
                if (std::has_single_bit(mask))
                    line +=
                        std::wstring(types[static_cast<unsigned>(std::countr_zero(mask))].brief) + L" free";
                else
                    line += L"Shared free";
            } else {
                line += types[code - 1].brief;
                if (snapshot.slots.occupied[i])
                    line += L" wired";
            }
        }
        for (unsigned s = 0; s < definition->moduleSlots; ++s) {
            grid::Cell cell{};
            cell.index = s;
            if (const auto spot = e.layout.cells[s]; spot != none) {
                cell.serial = s + 1;
                cell.installed = std::make_shared<grid::Part>(
                    part(snapshot.slots.typeCode[spot] - 1, snapshot, spot, *definition, e.refusal, ordered));
            } else if (e.projected.layout.cells[s] == none) {
                // New choices use the spots after the orders.
                auto after = snapshot;
                after.slots = e.projected.slots;
                for (unsigned t = 0; t < typeCount; ++t)
                    if (accepted >> t & 1)
                        cell.choices.push_back(part(t, after, none, *definition, e.refusal, ordered));
            }
            group.cells.push_back(std::move(cell));
        }
        v->groups.push_back(std::move(group));
    } catch (const std::exception& ex) {
        auto& e = entries[site];
        if (!e.error)
            loader->log("MBF transformer test blocked: %s", ex.what());
        e.error = true;
        e.revision = ++revision;
        v->blocked = true;
    }
    return v;
}
bool module_current(const grid::View& v) {
    if (!v.connection)
        return grid::current(v);
    std::lock_guard lock(guard);
    auto it = entries.find(v.site);
    return ready && grid::usable() && !pending && it != entries.end() && it->second.revision == v.revision &&
           it->second.paid == construction_requested();
}
std::vector<Marker> spot_markers(const grid::View& v, unsigned cell, unsigned type) {
    std::lock_guard lock(guard);
    std::vector<Marker> out;
    const auto it = entries.find(v.site);
    if (!v.connection || it == entries.end() || it->second.revision != v.revision ||
        cell >= it->second.layout.cells.size())
        return out;
    const auto& e = it->second;
    const auto& slots = e.snapshot.slots;
    const bool picking = type < typeCount;
    const auto chosen = picking ? none : e.layout.cells[cell];
    if (e.world.size() != slots.profile.size() || (!picking && chosen == none))
        return out;
    for (unsigned p = 0; p < slots.profile.size(); ++p) {
        const auto code = slots.typeCode[p];
        const auto access = slots.profile[p];
        const bool height = code                           ? types[code - 1].keepsHeight
                            : picking && has(access, type) ? types[type].keepsHeight
                                                           : keeps_height(access);
        Marker m{height ? e.world[p] : e.ground[p], p,
                 picking ? e.projected.slots.can_add(p, type) : p == chosen};
        if (code)
            m.world = e.world[p];
        m.label = std::to_string(p + 1) + ":";
        const auto add = [&](unsigned t) {
            if (m.label.back() != ':')
                m.label += ",";
            m.label += " ";
            for (const auto* c = types[t].brief; *c; ++c)
                m.label += static_cast<char>(*c);
        };
        if (code) {
            add(code - 1);
            if (slots.occupied[p])
                m.label += " wired";
        } else
            for (unsigned t = 0; t < typeCount; ++t)
                if (has(access, t))
                    add(t);
        out.push_back(std::move(m));
    }
    return out;
}
bool module_replace(const grid::View& v, unsigned slot, std::string_view id) {
    if (v.connection)
        return false;
    std::string old;
    for (const auto& group : v.groups)
        for (const auto& cell : group.cells)
            if (cell.index == slot && cell.installed)
                old = cell.installed->id;
    if (!grid::replace(v, slot, id))
        return false;
    // The new order has the highest rank. It is the last entry.
    if (const auto place = grid::queue_size(v.site); loader && place != 0)
        loader->log("MBF installation queued module=%.*s place=%zu replaces=%s", static_cast<int>(id.size()),
                    id.data(), place, old.c_str());
    return true;
}
unsigned module_limit(const grid::View& v, unsigned slot, const std::string& id) {
    if (!v.connection)
        return grid::install_limit(v, slot, id);
    std::lock_guard lock(guard);
    const auto it = entries.find(v.site);
    if (it == entries.end() || it->second.revision != v.revision)
        return 0;
    const auto& after = it->second.projected;
    for (unsigned type = 0; type < typeCount; ++type)
        if (id == types[type].id)
            return static_cast<unsigned>(placements(after, slot, type, after.slots.limit).size());
    return 0;
}
bool module_change(const grid::View& v, unsigned slot, std::string_view id, unsigned count,
                   const std::vector<unsigned>& spots) {
    if (!count || (id.empty() && count != 1))
        return false;
    if (!v.connection) {
        if (!grid::change(v, slot, id, count))
            return false;
        // The new order has the highest rank. It is the last entry.
        if (const auto place = grid::queue_size(v.site); loader && !id.empty() && place != 0)
            loader->log("MBF installation queued module=%.*s place=%zu", static_cast<int>(id.size()),
                        id.data(), place);
        return true;
    }
    const auto* definition = find_definition(v.site.asset);
    std::lock_guard lock(guard);
    auto it = entries.find(v.site);
    bool add = !id.empty();
    if (!ready || !definition || !grid::usable() || pending || v.blocked || it == entries.end() ||
        it->second.revision != v.revision || it->second.paid != construction_requested())
        return false;
    auto& e = it->second;
    const bool ordered = grid::queue_size(v.site) != 0;
    const auto& slots = e.snapshot.slots;
    if (slot >= e.layout.cells.size())
        return false;
    unsigned type = 0;
    if (add) {
        while (type < typeCount && id != types[type].id)
            ++type;
        if (type == typeCount)
            return false;
        // The orders reserve their spots and cells.
        auto plan = placements(e.projected, slot, type, count, spots);
        if (plan.size() != count)
            return false;
        auto recipe = cost(*definition, type);
        if (construction_requested() && recipe.days > 0) {
            // A paid order waits for a construction office.
            std::vector<grid::Installation> orders;
            orders.reserve(plan.size());
            for (const auto& item : plan)
                orders.push_back({v.site, e.snapshot.anchor, item.cell, grid::InstallPhase::queued, 0,
                                  e.snapshot.type, std::string(id), recipe, definition->spots[item.spot].id});
            if (e.refusal || !connections::add_all(std::move(orders)))
                return false;
            auto place = grid::queue_size(v.site) - plan.size();
            for (const auto& item : plan)
                loader->log("MBF connection order queued module=%s slot=%u point=%u id=%s place=%zu",
                            types[type].id, item.cell + 1, item.spot + 1,
                            definition->spots[item.spot].id.c_str(), ++place);
            e.revision = ++revision;
            return true;
        }
        if (ordered)
            return false;
        const auto first = plan.front();
        plan.erase(plan.begin());
        pending = Request{v.site, v.revision, slot, type, first.spot, true, std::move(plan)};
    } else {
        if (ordered)
            return false;
        const auto spot = e.layout.cells[slot];
        if (spot == none || !e.layout.accepts_removal(slots, slot, e.snapshot.moves[spot].why))
            return false;
        type = slots.typeCode[spot] - 1;
        pending = Request{v.site, v.revision, slot, type, spot, false, {}};
    }
    return true;
}
void service_connections() noexcept {
    std::lock_guard lock(guard);
    if (!pending)
        return;
    auto request = std::move(*pending);
    pending.reset();
    auto it = entries.find(request.site);
    if (!ready || !grid::usable() || it == entries.end() || it->second.revision != request.revision ||
        grid::queue_size(request.site) != 0)
        return;
    auto& e = it->second;
    const auto& before = e.snapshot;
    const unsigned s = request.type;
    const auto& type = types[s];
    bool writing = false;
    try {
        const auto* definition = find_definition(request.site.asset);
        auto* b = std::bit_cast<Byte*>(removal_building(request.site, before.type, before.anchor));
        const auto point = request.spot;
        if (!b || !definition || !bindings() ||
            inspect(b, before.type, request.site.asset, *definition) != before ||
            !(request.add ? e.layout.accepts_add(before.slots, request.slot, point, s)
                          : e.layout.accepts_removal(before.slots, request.slot, before.moves[point].why))) {
            if (b && connection_tool().building == std::bit_cast<Address>(b))
                log_tool(b);
            throw std::runtime_error("building or cable state changed");
        }
        Snapshot after;
        if (request.add) {
            auto result = append_verified(b, before, request.site.asset, *definition, point, s, writing);
            if (!result)
                throw std::runtime_error("line tool is open");
            after = std::move(*result);
        } else {
            const auto plan = before.moves[point];
            const auto expected = before.slots.removed(point, plan.why);
            const auto id = read<unsigned>(b, 0);
            loader->log("MBF transformer test remove module=%s building=%u ports=%u slot=%u point=%u id=%s "
                        "type=%s kind=%u direction=%s",
                        type.id, id, before.slots.size(), request.slot + 1, point + 1,
                        definition->spots[point].id.c_str(), type.name.data(), type.kind, direction_name(s));
            if (connection_tool().building == std::bit_cast<Address>(b))
                throw std::runtime_error("line tool is open");
            writing = true;
            remove_port(b, before.slots, point, plan);
            after = inspect(b, before.type, request.site.asset, *definition);
            if (after.slots != expected ||
                (plan.entry != none && !linked(network(b).ports, std::bit_cast<Address>(b))))
                throw std::runtime_error("port verification failed");
            loader->log(
                "MBF transformer test verified module=%s building=%u ports=%u type=%s kind=%u direction=%s",
                type.id, id, expected.size(), type.name.data(), type.kind, direction_name(s));
        }
        port_event(request.site, before, definition->spots[point].id, s,
                   request.add ? MBF_EVENT_PORT_ADDED : MBF_EVENT_PORT_REMOVED);
        e.layout.cells[request.slot] = request.add ? point : none;
        e.snapshot = std::move(after);
        e.world.clear(); // The next view makes the marker points again.
        e.revision = ++revision;
        e.error = false;
        // Check the updated building again on the next input refresh.
        if (!request.copies.empty()) {
            const auto next = request.copies.front();
            request.copies.erase(request.copies.begin());
            pending =
                Request{request.site, e.revision, next.cell, s, next.spot, true, std::move(request.copies)};
        }
    } catch (const std::exception& ex) {
        if (writing)
            ready = false;
        e.error = true;
        e.revision = ++revision;
        loader->log(
            "MBF transformer test failed module=%s disabled=%d type=%s kind=%u direction=%s reason=%s",
            type.id, !ready, type.name.data(), type.kind, direction_name(s), ex.what());
    } catch (...) {
        if (writing)
            ready = false;
        e.error = true;
        e.revision = ++revision;
        loader->log("MBF transformer test failed module=%s disabled=%d type=%s kind=%u direction=%s", type.id,
                    !ready, type.name.data(), type.kind, direction_name(s));
    }
}
void activate_connection(const grid::Installation& ticket, Byte* b) noexcept {
    std::lock_guard lock(guard);
    if (!ready || !grid::usable() || pending)
        return;
    bool writing = false;
    try {
        // The line tool keeps port data. Try again after it closes.
        if (!bindings() || connection_tool().building == std::bit_cast<Address>(b))
            return;
        unsigned type = 0;
        while (type < typeCount && ticket.module != types[type].id)
            ++type;
        const auto* definition = find_definition(ticket.site.asset);
        if (type == typeCount || !definition)
            throw std::runtime_error("building definition or module unavailable");
        unsigned spot = 0;
        while (spot < definition->spots.size() && definition->spots[spot].id != ticket.spot)
            ++spot;
        const auto before = inspect(b, ticket.type, ticket.site.asset, *definition);
        if (before.slots.toolBusy)
            return;
        // The cells of the orders that wait after this one.
        std::vector<unsigned> reserved;
        for (const auto& other : connections::queued(ticket.site))
            if (other.generation != ticket.generation)
                reserved.push_back(other.slot);
        if (!before.slots.can_add(spot, type))
            throw std::runtime_error("the spot is not free or does not exist");
        auto after = append_verified(b, before, ticket.site.asset, *definition, spot, type, writing, &ticket);
        if (!after)
            return;
        signals::order(ticket, MBF_EVENT_ORDER_COMPLETED, false);
        port_event(ticket.site, before, ticket.spot, type, MBF_EVENT_PORT_ADDED);
        const auto it = entries.find(ticket.site);
        if (it != entries.end()) {
            auto& e = it->second;
            // Without the same ports, the next view makes a new layout.
            if (e.snapshot.slots.index == before.slots.index && e.snapshot.anchor == before.anchor) {
                auto& cells = e.layout.cells;
                if (const auto cell = free_cell(cells, ticket.slot, reserved); cell != none)
                    cells[cell] = spot;
                e.snapshot = std::move(*after);
            }
            e.world.clear();
            e.revision = ++revision;
            e.error = false;
        }
        loader->log("MBF connection order complete module=%s point=%u", ticket.module.c_str(), spot + 1);
    } catch (const std::exception& ex) {
        if (writing) {
            ready = false;
            signals::order(ticket, MBF_EVENT_ORDER_FAILED);
        } else
            connections::abandon(ticket);
        inventory_notice(InventoryNotice::connection);
        loader->log("MBF connection order abandoned module=%s disabled=%d reason=%s", ticket.module.c_str(),
                    !ready, ex.what());
    } catch (...) {
        if (writing) {
            ready = false;
            signals::order(ticket, MBF_EVENT_ORDER_FAILED);
        } else
            connections::abandon(ticket);
        inventory_notice(InventoryNotice::connection);
        loader->log("MBF connection order abandoned module=%s disabled=%d", ticket.module.c_str(), !ready);
    }
}
bool connection_can_start(const grid::Installation& ticket) noexcept {
    try {
        const auto* definition = find_definition(ticket.site.asset);
        // The raw setting. Saved orders stay while the game has no maintenance.
        if (!construction_enabled() || !construction_available() || !definition)
            return false;
        for (const auto& spot : definition->spots)
            for (unsigned type = 0; type < typeCount; ++type)
                if (spot.id == ticket.spot && ticket.module == types[type].id && has(spot.accepts, type))
                    return true;
        return false;
    } catch (...) {
        return false;
    }
}
} // namespace mbf::native
