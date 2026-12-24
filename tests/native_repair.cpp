// The reconstruction bill with synthetic memory. No game code runs.
#include "equipment.hpp"
#include "grid.hpp"
#include "installation_bill.hpp"
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <list>
#include <mbf/wear.h>
#include <tesmio_api.h>
#include <vector>
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace mbf::native {
void start_inventory(const TsmHost&);
void start_installation(const TsmHost&, bool) noexcept;
void start_repair_bill(const TsmHost&) noexcept;
void service_installation(uint64_t) noexcept;
std::string building_anchor(const unsigned char*, std::string_view, uint32_t);
} // namespace mbf::native

namespace {
using namespace mbf;
using mbf::native::installation::Item;
using B = unsigned char;
using Build = int (*)(B*, B*, B, B*);
using Start = void (*)(B*, B*, B, B);
struct Vector {
    uintptr_t first{}, end{}, capacity{};
};
struct Stage {
    std::vector<B> data = std::vector<B>(0x21b8);
    std::vector<Item> items;
    Vector* list() {
        return reinterpret_cast<Vector*>(data.data() + 8);
    }
};
constexpr uintptr_t labour = 0x1234;
// Part of the test program. The hook helper accepts only the code of a loaded image.
alignas(4096) B image[0xae9000];
std::array<char, 32> steel{"steel"}, bricks{"bricks"};
B* exe{};
std::string lines;
Build detour{};
std::list<std::vector<Item>> grown;
std::list<std::vector<B>> stageMemory;
// Native builder settings.
int kind = 18, stageCount = 1;
bool noBricks{}, noGrow{}, twoWork{};

template <class T> void put(B* at, size_t offset, const T& value) {
    std::memcpy(at + offset, &value, sizeof(value));
}
void log_line(const char* format, ...) {
    char text[512]{};
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    lines += text;
    lines += '\n';
}
size_t count(const char* text) {
    size_t n{};
    for (auto at = lines.find(text); at != std::string::npos; at = lines.find(text, at + 1))
        ++n;
    return n;
}
uintptr_t lookup(B*, const char* name) {
    if (std::strcmp(name, "steel") == 0)
        return reinterpret_cast<uintptr_t>(steel.data());
    if (std::strcmp(name, "bricks") == 0 && !noBricks)
        return reinterpret_cast<uintptr_t>(bricks.data());
    return 0;
}
void grow(Vector* list, size_t additional) {
    if (noGrow)
        return;
    const auto size = (list->end - list->first) / sizeof(Item);
    auto& next = grown.emplace_back(size + additional);
    std::memcpy(next.data(), reinterpret_cast<void*>(list->first), size * sizeof(Item));
    list->first = reinterpret_cast<uintptr_t>(next.data());
    list->end = list->first + size * sizeof(Item);
    list->capacity = list->first + next.size() * sizeof(Item);
}
// Each call returns new stages with work 5.5 and 1 t steel. No spare capacity.
int native_build(B*, B*, B, B* output) {
    auto& memory = stageMemory.emplace_back(0x21b8 * static_cast<size_t>(stageCount));
    for (int i = 0; i < stageCount; ++i) {
        auto* stage = memory.data() + 0x21b8 * static_cast<size_t>(i);
        put(stage, 4, kind);
        auto& items = grown.emplace_back(std::vector<Item>{
            {labour, 0, 5.5F}, {twoWork ? labour : reinterpret_cast<uintptr_t>(steel.data()), 0, 1}});
        const auto first = reinterpret_cast<uintptr_t>(items.data());
        const auto end = first + items.size() * sizeof(Item);
        put(stage, 8, Vector{first, end, end});
    }
    const auto first = reinterpret_cast<uintptr_t>(memory.data());
    put(output, 0, Vector{first, first + memory.size(), first + memory.size()});
    return 5;
}
void void_stub() {}

size_t emit(size_t at, std::initializer_list<B> bytes) {
    std::memcpy(exe + at, bytes.begin(), bytes.size());
    return at + bytes.size();
}
template <class Fn> void jump(size_t at, Fn target) {
    emit(at, {0xff, 0x25, 0, 0, 0, 0});
    put(exe, at + 6, target);
}
struct Fixture {
    TsmHost host{};
    std::vector<B> building = std::vector<B>(0x1000), definition = std::vector<B>(0xb00);
    std::array<B*, 1> buildings{};
    grid::Site site{"plant", 12, -30};
    B* world{};
    B* object{};
    Fixture() {
        exe = image;
        DWORD old{};
        REQUIRE(VirtualProtect(image, sizeof(image), PAGE_EXECUTE_READWRITE, &old));
        host.exeBase = exe;
        host.exeSize = 0xae9000;
        host.log = log_line;
        host.readablePtr = [](const void* p, size_t) { return p ? 1 : 0; };
        host.configString = [](const char*, const char* section, const char*, char* out, int size,
                               const char* fallback) {
            const auto* value =
                std::strcmp(section, "ModuleInstallation") == 0 ? "workdays:8,steel:2,bricks:4" : fallback;
            return std::snprintf(out, static_cast<size_t>(size), "%s", value);
        };
        host.installInlineHook = [](void* entry, void* replacement, void** previous, const B*, size_t,
                                    const char*) {
            *previous = reinterpret_cast<void*>(&void_stub);
            if (static_cast<B*>(entry) == exe + 0x1c0a30) {
                *previous = reinterpret_cast<void*>(&native_build);
                detour = reinterpret_cast<Build>(replacement);
                jump(0x1c0a30, replacement); // The synthetic start calls this entry.
            }
            return 1;
        };
        // The exact bytes of each binding.
        emit(0x2b08c0,
             {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18});
        emit(0x2a83e0, {0x40, 0x55, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x8d, 0xac, 0x24,
                        0xa0, 0xc0, 0xff, 0xff});
        emit(0x455300, {0x40, 0x55, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x8d, 0xac, 0x24,
                        0xf0, 0x33, 0xff, 0xff});
        emit(0x450f50, {0x4c, 0x8b, 0xdc, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x81,
                        0xec, 0x40, 0x0a, 0, 0});
        emit(0x1c0a30, {0x40, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56,
                        0x41, 0x57, 0x48, 0x8d, 0xac, 0x24, 0x60, 0xde, 0xff, 0xff});
        // Resource lookup and vector growth: undo the prologue, then jump to the test function.
        auto at = emit(0x2c6380, {0x40, 0x55, 0x57, 0x41, 0x56, 0x48, 0x8b, 0xec, 0x48, 0x83, 0xec, 0x40});
        at = emit(at, {0x48, 0x83, 0xc4, 0x40, 0x41, 0x5e, 0x5f, 0x5d});
        jump(at, &lookup);
        at = emit(0xc9690, {0x48, 0x83, 0xec, 0x28, 0x4c, 0x8b, 0x51, 0x10});
        at = emit(at, {0x48, 0x83, 0xc4, 0x28});
        jump(at, &grow);
        // The other module construction bindings.
        emit(0x216300, {0x40, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83,
                        0xec, 0x70});
        emit(0x1c0880, {0x40, 0x53, 0x48, 0x83, 0xec, 0x30, 0x33, 0xc0, 0x48, 0x8b, 0xda, 0x48, 0x89, 0x82,
                        0xc8, 0x0e, 0, 0});
        emit(0x1c23df, {0xe8, 0x9c, 0xe4, 0xff, 0xff});
        emit(0x1c2096, {0xe8, 0x65, 0x42, 0x05, 0});
        // Start: the original entry, then set +879 and call the builder at the verified site.
        at = emit(0x1c1a50, {0x48, 0x8b, 0xc4, 0x48, 0x89, 0x50, 0x10, 0x48, 0x89, 0x48, 0x08, 0x55, 0x56,
                             0x57, 0x41, 0x54});
        at = emit(at, {0x41, 0x5c, 0x5f, 0x5e, 0x5d, 0xe9});
        put(exe, at, static_cast<int32_t>(0x1c1ae7 - (at + 4)));
        emit(0x1c1ae7,
             {0x48, 0x83, 0xec, 0x28, 0xc6, 0x82, 0x79, 0x08, 0,    0,    0x01, 0x4c, 0x8d, 0x8a, 0x10, 0x06,
              0,    0,    0x45, 0x33, 0xc0, 0xe8, 0x2f, 0xef, 0xff, 0xff, 0x48, 0x83, 0xc4, 0x28, 0xc3});

        world = exe + 0xa1ef20;
        object = building.data();
        std::memcpy(definition.data(), "plant", 6);
        put(definition.data(), 0x368, 7U);
        definition[0xa00] = 1;
        put(object, 0x318, definition.data());
        std::array<float, 16> matrix{};
        matrix[12] = site.x;
        matrix[14] = site.z;
        matrix[15] = 1;
        put(object, 0x320, matrix);
        put(object, 0x604, 1.0F);
        object[0xeb2] = 1;
        put(object, 0xec8, 0.5);
        buildings[0] = object;
        put(world, 0x5e4, 1);
        put(world, 0x11bb8, buildings.data());
        put(world, 0x11bc0, buildings.data() + 1);
        put(world, 0xc368, labour);
        mbf::native::start_inventory(host);
    }
    // One installed boiler. Full wear adds a quarter of its installation cost.
    void equipment() {
        auto& api = equipment_service();
        const MbfEquipment part{sizeof(MbfEquipment), "test:boiler", "test:boilers", 1};
        REQUIRE(api.registerEquipment(&part) == MBF_OK);
        const MbfBuildingGroup group{"test:boilers", "Boilers", 3, 1, part.id};
        const MbfBuildingProfile profile{sizeof(MbfBuildingProfile), 7, "plant", 1, &group};
        const MbfGridPart option{part.id, "Boiler", "Coal", nullptr, 3};
        REQUIRE(mbfGrid(&api)->configure(&profile, &option, 1, nullptr) == MBF_OK);
        const auto* rules = mbfWearRules(&api);
        REQUIRE(rules);
        REQUIRE(rules->bindBuilding(part.id, .25) == MBF_OK);
    }
    std::pair<int, std::vector<Item>> read(Vector stages, int days) {
        std::vector<Item> items;
        Vector list;
        std::memcpy(&list, reinterpret_cast<B*>(stages.first) + 8, sizeof(list));
        items.resize((list.end - list.first) / sizeof(Item));
        std::memcpy(items.data(), reinterpret_cast<void*>(list.first), items.size() * sizeof(Item));
        return {days, items};
    }
    std::pair<int, std::vector<Item>> preview(B machines = 0, B* from = nullptr) {
        Vector output;
        const int days = detour(from ? from : world, object, machines, reinterpret_cast<B*>(&output));
        return read(output, days);
    }
    std::pair<int, std::vector<Item>> start() {
        reinterpret_cast<Start>(exe + 0x1c1a50)(world, object, 0, 1);
        Vector output;
        std::memcpy(&output, object + 0x610, sizeof(output));
        return read(output, 0);
    }
};
const std::vector<Item> vanilla{{labour, 0, 5.5F}, {reinterpret_cast<uintptr_t>(steel.data()), 0, 1}};
std::vector<Item> repaired() {
    return {{labour, 0, 6.5F},
            {reinterpret_cast<uintptr_t>(steel.data()), 0, 1.25F},
            {reinterpret_cast<uintptr_t>(bricks.data()), 0, .5F}};
}
} // namespace

TEST_CASE("Reconstruction bills get the wear cost and module orders stay unchanged") {
    static Fixture f;
    INFO(lines);
    f.equipment();
    mbf::native::start_installation(f.host, true);
    REQUIRE(detour);
    CHECK(count("MBF module construction ready") == 1);
    CHECK(count("MBF repair cost ready") == 1);

    lines.clear();
    auto [days, bill] = f.preview();
    CHECK(days == 6);
    CHECK(bill == repaired());
    CHECK(lines.empty());
    CHECK(f.preview().second == repaired());

    CHECK(f.start().second == repaired());
    CHECK(count("MBF repair cost id=0 wear=0.5 modules=1 workdays=+1 steel=+0.25t bricks=+0.5t") == 1);
    CHECK(count("\n") == 1);

    // Each rejected or unrelated call keeps the native bill and return value.
    const auto unchanged = [&](std::pair<int, std::vector<Item>> result) {
        return result.first == 5 && result.second == vanilla;
    };
    lines.clear();
    CHECK(unchanged(f.preview(1)));
    CHECK(unchanged(f.preview(0, f.world + 8)));
    kind = 19;
    CHECK(unchanged(f.preview()));
    kind = 18;
    stageCount = 2;
    CHECK(unchanged(f.preview()));
    stageCount = 1;
    for (const double wear : {0., -1., 2.}) {
        put(f.object, 0xec8, wear);
        CHECK(unchanged(f.preview()));
    }
    put(f.object, 0xec8, .5);
    put(f.definition.data(), 0x368, 8U);
    CHECK(unchanged(f.preview()));
    put(f.definition.data(), 0x368, 7U);
    CHECK(lines.empty());

    noBricks = true;
    CHECK(unchanged(f.preview()));
    CHECK(unchanged(f.preview()));
    noBricks = false;
    noGrow = true;
    CHECK(unchanged(f.preview()));
    noGrow = false;
    twoWork = true;
    const auto doubled = f.preview();
    CHECK(doubled.first == 5);
    CHECK(doubled.second == std::vector<Item>{{labour, 0, 5.5F}, {labour, 0, 1}});
    twoWork = false;
    CHECK(count("MBF repair cost skipped") == 1); // Once for this building.

    // A module order has its own bill and never gets the repair cost.
    put(f.object, 0x879, static_cast<B>(0));
    const auto anchor = mbf::native::building_anchor(f.object, "plant", 7);
    REQUIRE(grid::change(*grid::view(f.site, 7, anchor), 1, "test:boiler"));
    CHECK(f.preview().second == repaired()); // A queued module does not count.
    lines.clear();
    mbf::native::service_installation(1000);
    CHECK(count("MBF installation started") == 1);
    CHECK(count("MBF repair cost") == 0);
    Vector output;
    std::memcpy(&output, f.object + 0x610, sizeof(output));
    CHECK(f.read(output, 0).second == std::vector<Item>{{labour, 0, 8},
                                                        {reinterpret_cast<uintptr_t>(steel.data()), 0, 2},
                                                        {reinterpret_cast<uintptr_t>(bricks.data()), 0, 4}});
}

// Runs in its own process: module construction is off.
TEST_CASE("The repair cost works without module construction", "[.off]") {
    static Fixture f;
    INFO(lines);
    f.equipment();
    mbf::native::start_repair_bill(f.host);
    REQUIRE(detour);
    CHECK(count("MBF repair cost ready") == 1);
    CHECK(count("MBF installation office search") == 0);
    CHECK(f.preview().second == repaired());
    CHECK(f.start().second == repaired());
}
