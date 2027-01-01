// The reconstruction bill with synthetic memory. No game code runs.
#include "equipment.hpp"
#include "grid.hpp"
#include "installation_bill.hpp"
#include "native_priority.hpp"
#include "native_section.hpp"
#include "resource_requests.hpp"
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
std::string building_anchor(const unsigned char*, std::string_view, uint32_t);
bool maintenance_off() noexcept;
bool construction_enabled() noexcept;
bool construction_requested() noexcept;
const wchar_t* construction_refusal(const unsigned char*) noexcept;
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
std::array<char, 32> steel{"steel"}, bricks{"bricks"}, wood{"wood"};
B* exe{};
std::string lines;
Build detour{};
using Assign = void (*)(B*, B*, B*, float, B, B);
Assign categoryAssign{};
unsigned assigned{};
void native_assignment(B*, B*, B*, float, B, B) {
    ++assigned;
}
std::list<std::vector<Item>> grown;
std::list<std::vector<B>> stageMemory;
// Native builder settings.
int kind = 18, stageCount = 1;
bool noBricks{}, noWood{}, noGrow{}, twoWork{};
unsigned woodLookups{};
// The machine flag of the last builder call.
B builderMachines{};
float machineWear{};
int machineReads{};
int flushes{};
double flushSeconds = -1;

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
    if (std::strcmp(name, "wood") == 0) {
        ++woodLookups;
        return noWood ? 0 : reinterpret_cast<uintptr_t>(wood.data());
    }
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
int native_build(B*, B*, B machines, B* output) {
    builderMachines = machines;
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
unsigned releases{}, repairs{};
void native_release(B*, B*) {
    ++releases;
}
void native_repair(B*, B*) {
    ++repairs;
}
int increases{};
// The game calculates the ordinary reconstruction amounts again in the live bill.
void native_increase(B*, B* b) {
    ++increases;
    Vector stages, list;
    std::memcpy(&stages, b + 0x610, sizeof(stages));
    std::memcpy(&list, reinterpret_cast<B*>(stages.first) + 8, sizeof(list));
    auto* items = reinterpret_cast<Item*>(list.first);
    items[0].required = 5.5F;
    items[1].required = 1;
}
float native_machine_wear(B*, B*) {
    ++machineReads;
    return machineWear;
}
void native_wear_flush(B*, B*, double seconds) {
    ++flushes;
    flushSeconds = seconds;
}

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
    std::vector<B> office = std::vector<B>(0x1200), officeDefinition = std::vector<B>(0xb00);
    std::array<B*, 2> buildings{};
    std::array<B*, 1> links{};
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
            if (static_cast<B*>(entry) == exe + 0x179d70) {
                *previous = reinterpret_cast<void*>(&native_release);
                jump(0x179d70, replacement);
            }
            if (static_cast<B*>(entry) == exe + 0x1c0880) {
                *previous = reinterpret_cast<void*>(&native_repair);
                jump(0x1c0880, replacement);
            }
            if (static_cast<B*>(entry) == exe + 0x17a5e0) {
                *previous = reinterpret_cast<void*>(&native_assignment);
                categoryAssign = reinterpret_cast<Assign>(replacement);
            }
            if (static_cast<B*>(entry) == exe + 0x1c0a30) {
                *previous = reinterpret_cast<void*>(&native_build);
                detour = reinterpret_cast<Build>(replacement);
                jump(0x1c0a30, replacement); // The synthetic start calls this entry.
            }
            if (static_cast<B*>(entry) == exe + 0x1c12f0) {
                *previous = reinterpret_cast<void*>(&native_increase);
                jump(0x1c12f0, replacement); // The synthetic wear increase calls this entry.
            }
            return 1;
        };
        // The exact bytes of each binding.
        emit(0x276c10, {0x48, 0x89, 0x4c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x40, 0x48, 0xc7, 0x44, 0x24,
                        0x20, 0xfe, 0xff, 0xff, 0xff});
        emit(0x17d500,
             {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x20});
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
        // Wear increase: undo the prologue, then jump to the test function.
        at = emit(0x1c12f0, {0x48, 0x8b, 0xc4, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48,
                             0x83, 0xec, 0x50});
        at = emit(at, {0x48, 0x83, 0xc4, 0x50, 0x41, 0x5f, 0x41, 0x5e, 0x41, 0x5d, 0x41, 0x5c, 0x5f});
        jump(at, &native_increase);
        // The call of the wear function at 1C05D0, with a stack frame around it.
        emit(0x1c05cc, {0x48, 0x83, 0xec, 0x28, 0xe8, 0x1b, 0x0d, 0, 0, 0x48, 0x83, 0xc4, 0x28, 0xc3});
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
        put(world, 0x5cc, 1);
        put(world, 0xc368, labour);
        mbf::native::start_inventory(host);
    }
    void completion_bindings() {
        emit(0x179d70, {0x48, 0x8b, 0xc4, 0x48, 0x89, 0x50, 0x10, 0x48, 0x89, 0x48, 0x08, 0x55, 0x53, 0x56,
                        0x57, 0x41, 0x54});
        emit(0x171dc3, {0x44, 0x38, 0xbf, 0x08, 0x06, 0, 0, 0x0f, 0x85, 0x79, 0x18, 0, 0,
                        0x44, 0x38, 0xbf, 0x09, 0x06, 0, 0, 0x0f, 0x85, 0x6c, 0x18, 0, 0});
        emit(0x17475b, {0x41, 0x0f, 0x28, 0xc7, 0xf3, 0x0f, 0x59, 0x42, 0x0c, 0xf3, 0x0f, 0x11, 0x42, 0x08});
        emit(0x174792, {0x44, 0x0f, 0x2f, 0xff, 0x0f, 0x82, 0x1e, 0x13, 0, 0});
        emit(0x9514fc, {0x72, 0xf9, 0x7f, 0x3f});
        emit(0x174a51, {0xe8, 0x1a, 0x53, 0, 0, 0x45, 0x84, 0xe4, 0x0f, 0x84, 0xf1, 0, 0, 0});
        emit(0x179f71, {0x66, 0xc7, 0x87, 0x08, 0x06, 0, 0, 0, 0});
        emit(0x174b43, {0xe8, 0x48, 0xd8, 0x04, 0});
    }
    // Run only the verified call, with a stack frame around it.
    void completion_call(size_t call, B* target) {
        emit(call - 4, {0x48, 0x83, 0xec, 0x28});
        emit(call + 5, {0x48, 0x83, 0xc4, 0x28, 0xc3});
        reinterpret_cast<void (*)(B*, B*)>(exe + call - 4)(world, target);
    }
    // The bytes of the native priority. 'wrong' changes one of them.
    void priority_bindings(bool wrong = false) {
        emit(0x1c31b0, {0x0f, 0x57, 0xdb, 0x48, 0x85, 0xd2, 0x74, 0x5f, 0x48, 0x8b,
                        0x82, 0x18, 0x03, 0x00, 0x00, 0x48, 0x85, 0xc0, 0x74, 0x53});
        emit(0x1c0470, {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x20,
                        0x83, 0xb9, 0xe4, 0x05, 0x00, 0x00, 0x00, 0x48, 0x8b, 0xda});
        emit(0x15ec34, {0x41, 0x80, 0xbd, 0xbc, 0x11, 0x00, 0x00, 0x00});
        emit(0x15ec3e, {0x41, 0x0f, 0x2f, 0xad, 0x54, 0x0e, 0x00, 0x00});
        emit(0x15ec4d, {0x41, 0x80, 0xbd, 0xbd, 0x11, 0x00, 0x00, 0x00});
        emit(0x15ec5b, {0xf3, 0x41, 0x0f, 0x10, 0x85, 0x50, 0x0e, 0x00, 0x00});
        emit(0x15f73f, {0xf3, 0x0f, 0x58, 0x86, 0xc0, 0x0f, 0x00, 0x00});
        emit(0x1622f0,
             {0x48, 0x83, 0xec, 0x28, 0x4c, 0x8b, 0xd2, 0x45, 0x32, static_cast<B>(wrong ? 0 : 0xdb)});
    }
    // A finished construction office that wants worn buildings. The world has two buildings.
    void add_office() {
        officeDefinition[0] = 'o';
        put(officeDefinition.data(), 0x368, 0xcU);
        auto* o = office.data();
        put(o, 0, 1U);
        put(o, 0x318, officeDefinition.data());
        put(o, 0x604, 1.0F);
        put(o, 0xfc0, 10.0F);
        put(o, 0xe50, 0.3F);
        put(o, 0xe54, 0.3F);
        buildings[1] = o;
        put(world, 0x11bc0, buildings.data() + 2);
    }
    void link_office(bool linked) {
        links[0] = office.data();
        const auto first = reinterpret_cast<uintptr_t>(links.data());
        const auto end = first + (linked ? sizeof(B*) : 0);
        put(object, 0x880, Vector{first, end, first + sizeof(B*)});
    }
    // The game starts a job with the machine replacement flag.
    void machine_start() {
        emit(0x1c1ae7 + 18, {0x41, 0xb0, 0x01});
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
    // The boiler follows building wear. The pump follows machine wear.
    void mixed_equipment() {
        auto& api = equipment_service();
        register_definitions("mixed", R"({"version":1,"equipment":[
            {"id":"test:boiler","category":"test:boilers","slots":1,"wear":{"input":"building"}},
            {"id":"test:pump","category":"test:pumps","slots":1,"wear":{"input":"machine"}}]})",
                             "test");
        const MbfBuildingGroup groups[]{{"test:boilers", "Boilers", 1, 1, "test:boiler"},
                                        {"test:pumps", "Pumps", 1, 1, "test:pump"}};
        const MbfBuildingProfile profile{sizeof(MbfBuildingProfile), 7, "plant", 2, groups};
        const MbfGridPart options[]{{"test:boiler", "Boiler", "Coal", nullptr, 1},
                                    {"test:pump", "Pump", "Water", nullptr, 1}};
        REQUIRE(mbfGrid(&api)->configure(&profile, options, 2, nullptr) == MBF_OK);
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
    void increase_wear() {
        reinterpret_cast<void (*)(B*, B*)>(exe + 0x1c05cc)(world, object);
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
#ifdef MBF_DEVELOPER_PROBES
    CHECK(count("MBF repair cost id=0 wear=0.5 modules=1 workdays=+1 steel=+0.25t bricks=+0.5t") == 1);
    CHECK(count("\n") == 1);
#else
    CHECK(lines.empty());
#endif

    // An ordinary reconstruction keeps the native behaviour after a wear increase.
    f.increase_wear();
    CHECK(increases == 1);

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
    CHECK(f.preview().second == repaired());                 // A queued module does not count.
    CHECK_FALSE(mbf::native::module_order_active(f.object)); // Queued, not active.
    lines.clear();
    mbf::native::service_installation(1000);
    CHECK(count("MBF installation started") == 1);
    CHECK(count("MBF repair cost") == 0);
    CHECK(mbf::native::module_order_active(f.object));
    Vector output;
    std::memcpy(&output, f.object + 0x610, sizeof(output));
    CHECK(f.read(output, 0).second == std::vector<Item>{{labour, 0, 8},
                                                        {reinterpret_cast<uintptr_t>(steel.data()), 0, 2},
                                                        {reinterpret_cast<uintptr_t>(bricks.data()), 0, 4}});

    // The game starts the active order again. The module bill and the supplied amounts stay.
    Vector live;
    std::memcpy(&live, reinterpret_cast<B*>(output.first) + 8, sizeof(live));
    auto* items = reinterpret_cast<Item*>(live.first);
    items[0].supplied = 3;
    items[1].supplied = 1;
    lines.clear();
    const std::vector<Item> suppliedBill{{labour, 3, 8},
                                         {reinterpret_cast<uintptr_t>(steel.data()), 1, 2},
                                         {reinterpret_cast<uintptr_t>(bricks.data()), 0, 4}};
    CHECK(f.start().second == suppliedBill);
    CHECK(mbf::native::module_order_active(f.object));
    CHECK(count("MBF installation bill kept") == 1);
    CHECK(count("supplied work=3") == 1);
    CHECK(count("MBF installation restart callers") == 0);
    CHECK(count("MBF repair cost") == 0);
#ifdef MBF_DEVELOPER_PROBES
    mbf::native::start_construction_probe(f.host, "plant");
    CHECK(mbf::native::tracing_construction("plant"));
    CHECK_FALSE(mbf::native::tracing_construction("other"));
    CHECK(f.start().second == suppliedBill);
    CHECK(count("MBF installation restart callers") == 1);
#endif
    mbf::native::service_installation(2000);
    CHECK(count("MBF installation stopped") == 0);
    CHECK(mbf::native::module_order_active(f.object));

    // A wear increase keeps the module bill and the supplied amounts.
    const auto liveBill = [&] {
        Vector stages;
        std::memcpy(&stages, f.object + 0x610, sizeof(stages));
        return f.read(stages, 0).second;
    };
    lines.clear();
    increases = 0;
    f.increase_wear();
    f.increase_wear();
    CHECK(increases == 0);
    CHECK(liveBill() == suppliedBill);
    mbf::native::service_installation(2500);
    CHECK(mbf::native::module_order_active(f.object));
    CHECK(count("MBF installation bill kept after wear increase module=test:boiler id=0") == 1);
    CHECK(count("\n") == 1);

    // A cancelled order stops one time. The next start is an ordinary reconstruction.
    put(f.object, 0x879, static_cast<B>(0));
    mbf::native::service_installation(3000);
    CHECK(count("MBF installation lost id=0 module=test:boiler") == 1);
#ifdef MBF_DEVELOPER_PROBES
    CHECK(count("firstRequired=") == 1);
#else
    CHECK(count("firstRequired=") == 0);
#endif
    CHECK(count("MBF installation stopped") == 1);
    CHECK_FALSE(mbf::native::module_order_active(f.object));
    CHECK(f.start().second == repaired());
    // The order is gone. The native function runs.
    f.increase_wear();
    CHECK(increases == 1);

    // A new building has zero wear. The order waits five seconds, then starts.
    const std::vector<Item> moduleBill{{labour, 0, 8},
                                       {reinterpret_cast<uintptr_t>(steel.data()), 0, 2},
                                       {reinterpret_cast<uintptr_t>(bricks.data()), 0, 4}};
    const auto queue = [&](double deferred) {
        put(f.object, 0x879, static_cast<B>(0));
        put(f.object, 0xec8, 0.);
        put(f.object, 0xeb8, deferred);
        REQUIRE(grid::change(*grid::view(f.site, 7, anchor), 1, "test:boiler"));
        lines.clear();
    };
    const auto installed = [&] {
        Vector stages;
        std::memcpy(&stages, f.object + 0x610, sizeof(stages));
        return f.read(stages, 0).second;
    };
    queue(0);
    mbf::native::service_installation(4000);
    mbf::native::service_installation(8750);
    CHECK(count("MBF installation started") == 0);
    CHECK(count("MBF installation waits for wear id=0 module=test:boiler") == 1);
    CHECK(count("\n") == 1);
    CHECK_FALSE(mbf::native::module_order_active(f.object));
    mbf::native::service_installation(9000);
    CHECK(count("MBF installation started") == 1);
    CHECK(count("MBF installation starts at zero wear id=0") == 1);
    CHECK(installed() == moduleBill);
    CHECK(mbf::native::module_order_active(f.object));

    // Cancel. Then deferred wear starts the next order at the first service call.
    put(f.object, 0x879, static_cast<B>(0));
    mbf::native::service_installation(10000);
    CHECK(count("MBF installation stopped") == 1);
    queue(.25);
    mbf::native::service_installation(11000);
    CHECK(count("MBF installation started") == 1);
    CHECK(count("zero wear") == 0);
    CHECK(count("waits for wear") == 0);
    CHECK(installed() == moduleBill);
    CHECK(mbf::native::module_order_active(f.object));
    double wear{}, deferred{};
    std::memcpy(&wear, f.object + 0xec8, sizeof(wear));
    std::memcpy(&deferred, f.object + 0xeb8, sizeof(deferred));
    CHECK(wear == 0); // The service never writes wear.
    CHECK(deferred == .25);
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

// Runs in its own process: module construction is off.
TEST_CASE("Machine replacement bills get the machine wear cost", "[.machines]") {
    static Fixture f;
    INFO(lines);
    f.mixed_equipment();
    f.priority_bindings();
    mbf::native::start_repair_bill(f.host);
    REQUIRE(detour);
    jump(0x1c31b0, &native_machine_wear);
    const std::vector<Item> replaced{{labour, 0, 7.5F},
                                     {reinterpret_cast<uintptr_t>(steel.data()), 0, 1.5F},
                                     {reinterpret_cast<uintptr_t>(bricks.data()), 0, 1}};
    const auto unchanged = [&](std::pair<int, std::vector<Item>> result) {
        return result.first == 5 && result.second == vanilla;
    };
    machineWear = 1;

    // Kind 18 has building wear .5 and the boiler. Kind 19 has machine wear 1 and the pump.
    kind = 19;
    lines.clear();
    const auto preview = f.preview(1);
    CHECK(preview.first == 7);
    CHECK(preview.second == replaced); // The bricks are a new material.
    CHECK(lines.empty());
    kind = 18;
    CHECK(f.preview().second == repaired());
    CHECK(f.start().second == repaired());
#ifdef MBF_DEVELOPER_PROBES
    CHECK(count("MBF repair cost id=0 wear=0.5 modules=1") == 1);
#else
    CHECK(lines.empty());
#endif

    // The building wear is not necessary for a machine replacement.
    put(f.object, 0xec8, 0.);
    f.machine_start();
    kind = 19;
    lines.clear();
    CHECK(f.start().second == replaced);
    CHECK(builderMachines == 1);
#ifdef MBF_DEVELOPER_PROBES
    CHECK(count("MBF repair cost machines id=0 wear=1 modules=1 workdays=+2 steel=+0.5t bricks=+1t") == 1);
    CHECK(count("\n") == 1);
#else
    CHECK(lines.empty());
#endif
    put(f.object, 0xec8, .5);

    // The job kind must agree with the flag of the builder.
    lines.clear();
    CHECK(unchanged(f.preview(0)));
    kind = 18;
    CHECK(unchanged(f.preview(1)));
    kind = 19;
    CHECK(unchanged(f.preview(1, f.world + 8)));
    machineWear = 0;
    CHECK(unchanged(f.preview(1)));
    machineWear = 1;
    CHECK(lines.empty());
    noBricks = true;
    CHECK(unchanged(f.preview(1)));
    CHECK(unchanged(f.preview(1)));
    noBricks = false;
    CHECK(count("MBF repair cost skipped") == 1);

    // Only a module with building wear stays.
    const auto anchor = mbf::native::building_anchor(f.object, "plant", 7);
    REQUIRE(grid::change(*grid::view(f.site, 7, anchor), 1, {}));
    CHECK(unchanged(f.preview(1)));
    kind = 18;
    CHECK(f.preview().second == repaired());
}

namespace {
std::wstring status_text(Fixture& f) {
    const auto* text = mbf::native::queue_status(f.site, f.object);
    return text ? text : L"";
}
std::string anchor_of(Fixture& f) {
    return mbf::native::building_anchor(f.object, "plant", 7);
}
size_t orders(Fixture& f) {
    return grid::queue(f.site).size();
}
} // namespace

TEST_CASE("Only an active module order can cause a bill warning at completion", "[.completion]") {
    using namespace mbf::native;
    static Fixture f;
    INFO(lines);
    f.equipment();
    f.completion_bindings();
    start_installation(f.host, true);
    REQUIRE(count("MBF installation funding ready") == 1);
    const auto release = [&](B* target) { f.completion_call(0x174a51, target); };
    const auto repair = [&](B* target) { f.completion_call(0x1c23df, target); };

    // Native work targets can have no building definition.
    std::vector<B> other(0x1000);
    other[0x879] = 1;
    release(other.data());
    repair(other.data());
    CHECK(releases == 1);
    CHECK(repairs == 1);
    CHECK_FALSE(inventory_notice_pending(InventoryNotice::bill));
    CHECK(count("funding unavailable") == 0);
    CHECK(count("completion identity unavailable") == 0);

    REQUIRE(grid::change(*grid::view(f.site, 7, anchor_of(f)), 1, "test:boiler"));
    // A queued order is not the native job that is finishing.
    f.host.readablePtr = [](const void* p, size_t) { return p && p != f.object + 0x879 ? 1 : 0; };
    release(f.object);
    CHECK(releases == 2);
    CHECK_FALSE(inventory_notice_pending(InventoryNotice::bill));
    f.host.readablePtr = [](const void* p, size_t) { return p ? 1 : 0; };
    service_installation(1000);
    REQUIRE(module_order_active(f.object));
    release(other.data());
    CHECK(releases == 3);
    CHECK_FALSE(inventory_notice_pending(InventoryNotice::bill));

    // A real order with unreadable funding flags must still warn and require the full bill.
    f.host.readablePtr = [](const void* p, size_t) { return p && p != f.object + 0x608 ? 1 : 0; };
    release(f.object);
    CHECK(releases == 4);
    CHECK(clear_inventory_notice(InventoryNotice::bill));
    CHECK(count("funding unavailable") == 1);
    f.host.readablePtr = [](const void* p, size_t) { return p ? 1 : 0; };
    f.object[0x879] = 0;
    repair(f.object);
    CHECK(repairs == 1);
    CHECK(count("native completion verified=0") == 1);
    REQUIRE(module_order_active(f.object));

    // A verified payment can complete this order even with a short material delivery.
    f.object[0x879] = 1;
    f.object[0x608] = 1;
    auto& work = grown.back().front();
    REQUIRE(work.resource == labour);
    work.supplied = work.required;
    release(f.object);
    CHECK(releases == 5);
    f.object[0x879] = f.object[0x608] = 0;
    repair(f.object);
    CHECK(repairs == 1);
    CHECK(count("native completion verified=1") == 1);
    CHECK(count("full=0 funded=1") == 1);
#ifdef MBF_DEVELOPER_PROBES
    CHECK(count("MBF installation bill id=0 item=") > 0);
#else
    CHECK(count("MBF installation bill id=") == 0);
#endif
    CHECK_FALSE(inventory_notice_pending(InventoryNotice::bill));
    CHECK_FALSE(module_order_active(f.object));
}

TEST_CASE("Only automatic category order creation uses the wear threshold", "[.category]") {
    const auto service = mbf::native::priority::order_search(true);
    CHECK(service.kind == 7);
    CHECK(service.score == 1.F);
    const auto install = mbf::native::priority::order_search(false);
    CHECK(install.kind == 6);
    CHECK(install.score == 1.F);
    static Fixture f;
    INFO(lines);
    f.equipment();
    f.priority_bindings();
    emit(0x17a5e0,
         {0x48, 0x8b, 0xc4, 0xf3, 0x0f, 0x11, 0x58, 0x20, 0x4c, 0x89, 0x40, 0x18, 0x48, 0x89, 0x50, 0x10});
    mbf::native::start_installation(f.host, true);
    REQUIRE(categoryAssign);
    jump(0x1c31b0, &native_machine_wear);
    jump(0x1c0470, &native_wear_flush);
    f.add_office();
    auto* office = f.office.data();
    put(office, 0xfc8, 1000);
    office[0x11bd] = 1;
    office[0x11bc] = 1;
    put(f.world, 0x5bc, 1960);
    mbf::native::service_installation(1000);
    put(f.world, 0x5bc, 1965);
    mbf::native::service_installation(2000);
    REQUIRE_FALSE(grid::installation(f.site));
    office[0x11bc] = 0;
    put(office, 0xe54, .6F);
    mbf::native::service_installation(3000);
    CHECK_FALSE(grid::installation(f.site));
    put(office, 0xe54, .5F);
    put(office, 0xfc8, 10);
    mbf::native::service_installation(4000);
    CHECK_FALSE(grid::installation(f.site));
    put(office, 0xfc8, 1000);
    put(f.object, 0xec8, 0.);
    mbf::native::service_installation(5000);
    CHECK_FALSE(grid::installation(f.site));
    put(f.object, 0xec8, .00001);
    mbf::native::service_installation(6000);
    auto ticket = grid::installation(f.site);
    REQUIRE(ticket);
    CHECK(ticket->service == "test:boilers");
    CHECK(ticket->serviceWear == .5F);
    CHECK(ticket->recipe.days == 4);
    REQUIRE(ticket->phase == grid::InstallPhase::active);
    // An office with a higher threshold can take a job that already exists.
    put(office, 0xe54, .9F);
    categoryAssign(f.world, office, f.object, 50, 1, 0);
    CHECK(assigned == 1);
    office[0x11bc] = 1;
    categoryAssign(f.world, office, f.object, 50, 1, 0);
    CHECK(assigned == 1);
    categoryAssign(f.world, office, f.object, 50, 0, 0);
    CHECK(assigned == 2);
    f.object[0x879] = 0;
    mbf::native::service_installation(7000);
    CHECK_FALSE(grid::installation(f.site));
    auto rows = grid::maintenance(f.site, 7, anchor_of(f));
    REQUIRE(rows.size() == 1);
    CHECK(rows.front().wear == .5);

    // Manually request service below the office threshold. The bill stays at half cost.
    office[0x11bc] = 0;
    REQUIRE(grid::order_service(f.site, 7, anchor_of(f), rows.front()));
    mbf::native::service_installation(8000);
    ticket = grid::installation(f.site);
    REQUIRE(ticket);
    REQUIRE(ticket->phase == grid::InstallPhase::active);
    CHECK(ticket->recipe.days == 4);
    CHECK(ticket->serviceWear == .5F);
    categoryAssign(f.world, office, f.object, 50, 1, 0);
    CHECK(assigned == 3);
    office[0x11bc] = 1;
    categoryAssign(f.world, office, f.object, 50, 1, 0);
    CHECK(assigned == 3);
}
TEST_CASE("Maintenance searches share a bounded pass and reset with the world", "[.scan]") {
    static Fixture f;
    INFO(lines);
    f.equipment();
    f.priority_bindings();
    emit(0x17a5e0,
         {0x48, 0x8b, 0xc4, 0xf3, 0x0f, 0x11, 0x58, 0x20, 0x4c, 0x89, 0x40, 0x18, 0x48, 0x89, 0x50, 0x10});
    mbf::native::start_installation(f.host, true);
    REQUIRE(categoryAssign);
    jump(0x1c31b0, &native_machine_wear);
    jump(0x1c0470, &native_wear_flush);
    put(f.world, 0x5bc, 1960);
    f.add_office();
    // Targets without a building definition still go to the original assignment function.
    std::vector<B> target(0x1000);
    target[0x879] = 1;
    categoryAssign(f.world, f.office.data(), target.data(), 0, 1, 0);
    CHECK(assigned == 1);
    CHECK(count("cannot check maintenance assignment") == 0);

    constexpr unsigned size = 1152;
    std::vector<std::vector<B>> data(size, f.building);
    std::vector<B*> buildings(size);
    auto other = f.definition;
    std::memcpy(other.data(), "house", 6);
    for (unsigned i = 0; i < size; ++i) {
        auto* b = data[i].data();
        buildings[i] = b;
        put(b, 0, i);
        put(b, 0x318, other.data());
        put(b, 0x350, static_cast<float>(i));
    }
    buildings.front() = f.object;
    buildings.back() = f.office.data();
    put(f.office.data(), 0, size - 1);
    put(f.world, 0x11bb8, buildings.data());
    put(f.world, 0x11bc0, buildings.data() + size);
    static unsigned reads{};
    static const void* hidden{};
    f.host.readablePtr = [](const void* p, size_t) {
        ++reads;
        return p && p != hidden ? 1 : 0;
    };
    const auto refresh = [&](uint64_t now) {
        reads = 0;
        mbf::native::service_installation(now);
        CHECK(reads < 400);
        return reads;
    };
    // A module must wait until the search has included the last office.
    REQUIRE(grid::change(*grid::view(f.site, 7, anchor_of(f)), 1, "test:boiler"));
    hidden = &buildings[73];
    for (unsigned frame = 0; frame < 16; ++frame)
        CHECK(refresh(1000 + frame * 10) > 0);
    CHECK(refresh(1200) == 0);
    CHECK(refresh(1249) == 0);
    CHECK(refresh(1250) > 0);
    CHECK(refresh(1260) > 0);
    CHECK(refresh(1270) == 0);
    CHECK(count("MBF installation started") == 0);
    CHECK(count("MBF installation hold") == 0);
    CHECK(refresh(1500) > 0);
    CHECK(count("MBF installation hold id=0 for building reconstruction") == 1);
    CHECK(count("MBF installation started") == 0);

    // Cancel a partial pass. The next world has only matching profiles.
    mbf::native::reset_installation();
    grid::clear();
    hidden = nullptr;
    for (unsigned i = 1; i < 16; ++i)
        put(buildings[i], 0x318, f.definition.data());
    put(f.world, 0x11bc0, buildings.data() + 16);
    // A bad field at the first site must not skip the next seven candidates.
    hidden = f.object + 0x604;
    CHECK(refresh(1510) > 100);
    CHECK(count("category scan skipped id=0") == 1);
    hidden = nullptr;
    CHECK(refresh(1520) > 100);
    CHECK(refresh(1530) == 0);
    CHECK(refresh(1760) > 0);
    put(f.world, 0x5e4, 0);
    CHECK(refresh(1770) <= 1);
    CHECK(refresh(1780) == 0);

    // Two waiting buildings share two offices. Each office is sampled once per
    // update. Machine wear is read once per target and only when enabled.
    mbf::native::reset_installation();
    grid::clear();
    grid::set_free(false);
    put(f.world, 0x5e4, 1);
    auto second = f.office;
    buildings[1] = f.office.data();
    buildings[3] = second.data();
    put(buildings[1], 0, 1U);
    put(buildings[3], 0, 3U);
    put(f.world, 0x11bc0, buildings.data() + 4);
    const grid::Site otherSite{"plant", 2, f.site.z};
    const auto otherAnchor = mbf::native::building_anchor(buildings[2], "plant", 7);
    REQUIRE(grid::change(*grid::view(f.site, 7, anchor_of(f)), 1, "test:boiler"));
    REQUIRE(grid::change(*grid::view(otherSite, 7, otherAnchor), 1, "test:boiler"));
    static unsigned samples{};
    f.host.readablePtr = [](const void* p, size_t bytes) {
        if (bytes == 0x11be)
            ++samples;
        return p ? 1 : 0;
    };
    machineReads = 0;
    mbf::native::service_installation(2000);
    CHECK(samples == 2);
    CHECK(machineReads == 2);
    CHECK(grid::heads().size() == 2);
    buildings[1][0x11bc] = 1;
    buildings[3][0x11bc] = 1;
    mbf::native::service_installation(2250);
    CHECK(samples == 4);
    CHECK(machineReads == 2);
    CHECK(grid::heads().size() == 2);
    CHECK(count("MBF installation started") == 0);
    CHECK(count("category scan skipped") == 1);
    CHECK(count("MBF installation unavailable") == 0);

    // A verified load already knows the last office before the first queue tick.
    mbf::native::reset_installation();
    grid::clear();
    lines.clear();
    buildings[1] = data[1].data();
    buildings[3] = data[3].data();
    put(f.world, 0x11bc0, buildings.data() + size);
    auto* last = f.office.data();
    put(last, 0, size - 1);
    mbf::native::publish_offices({{size - 1, reinterpret_cast<uintptr_t>(last)}});
    REQUIRE(grid::change(*grid::view(f.site, 7, anchor_of(f)), 1, "test:boiler"));
    samples = 0;
    mbf::native::service_installation(3000);
    CHECK(samples == 1);
    CHECK(count("MBF installation hold id=0 for building reconstruction") == 1);

    // Construction can precede both the ID assignment and the completion of the office.
    mbf::native::office_building_changed(second.data(), true);
    buildings[size - 2] = second.data();
    put(second.data(), 0, size - 2);
    put(second.data(), 0x604, 0.5F);
    mbf::native::service_installation(3250);
    CHECK(samples == 3);
    put(second.data(), 0x604, 1.F);
    mbf::native::service_installation(3500);
    CHECK(samples == 5);

    // Removing the new office moves the last office outside the current maintenance batch.
    mbf::native::office_building_changed(second.data(), false);
    buildings[size - 2] = last;
    put(last, 0, size - 2);
    put(f.world, 0x11bc0, buildings.data() + size - 1);
    mbf::native::service_installation(3750);
    CHECK(samples == 6);
    CHECK(count("MBF installation started") == 0);
    // Reuse the same address for a non-office. It cannot provide service.
    mbf::native::office_building_changed(last, false);
    mbf::native::office_building_changed(last, true);
    put(last, 0x318, other.data());
    mbf::native::service_installation(4000);
    CHECK(samples == 6);
    CHECK(count("MBF installation started") == 1);

    // An unmarked save has no inventory pass. Temporary IDs cannot publish a partial list.
    mbf::native::reset_installation();
    grid::clear();
    lines.clear();
    f.object[0x879] = 0;
    put(last, 0x318, f.officeDefinition.data());
    put(last, 0, size);
    mbf::native::discover_offices();
    CHECK(count("construction office search deferred") == 1);
    CHECK(count("construction offices ready") == 0);
    put(last, 0, size - 2);
    mbf::native::discover_offices();
    CHECK(count("construction offices ready. Count=1") == 1);
    REQUIRE(grid::change(*grid::view(f.site, 7, anchor_of(f)), 1, "test:boiler"));
    mbf::native::service_installation(4500);
    CHECK(count("MBF installation hold id=0 for building reconstruction") == 1);
    CHECK(count("MBF installation started") == 0);
}
// Runs in its own process: the priority bindings are correct.
TEST_CASE("Native reconstruction and machine replacement go before a queued module", "[.priority]") {
    static Fixture f;
    INFO(lines);
    f.equipment();
    f.priority_bindings();
    mbf::native::start_installation(f.host, true);
    REQUIRE(detour);
    CHECK(count("MBF native priority ready") == 1);
    jump(0x1c31b0, &native_machine_wear);
    jump(0x1c0470, &native_wear_flush);
    f.add_office();
    auto* office = f.office.data();
    const auto view = [&] { return grid::view(f.site, 7, anchor_of(f)); };
    const auto stop = [&] {
        put(f.object, 0x879, static_cast<B>(0));
        uint64_t next = 0;
        while (auto ticket = grid::installation(f.site)) {
            REQUIRE(grid::abandon(*ticket));
            REQUIRE(++next < 10);
        }
    };
    uint64_t now = 1000;
    const auto tick = [&](float timer) {
        put(office, 0xfc0, timer);
        mbf::native::service_installation(now += 1000);
    };
    REQUIRE(grid::change(*view(), 1, "test:boiler"));
    REQUIRE(grid::change(*view(), 2, "test:boiler"));
    lines.clear();
    tick(10);
    CHECK(count("MBF installation started") == 0);
    CHECK(count("MBF installation hold id=0 for building reconstruction") == 1);
    CHECK(status_text(f) == L"Waiting for building reconstruction.");

    // A busy building waits. The queue stays.
    f.link_office(true);
    tick(11);
    f.link_office(false);
    put(f.object, 0x879, static_cast<B>(1));
    tick(12);
    CHECK(status_text(f) == L"Native job in progress.");
    put(f.object, 0x879, static_cast<B>(0));
    put(f.world, 0x5e4, 0);
    tick(13);
    CHECK(status_text(f).empty()); // The order completes without cost.
    put(f.world, 0x5e4, 1);
    put(f.object, 0x604, 0.5F);
    tick(13);
    put(f.object, 0x604, 1.0F);
    CHECK(count("MBF installation stopped") == 0);
    CHECK(orders(f) == 2);

    // The office scans and takes no job. The module starts.
    tick(14);
    CHECK(count("MBF installation started") == 0);
    tick(1);
    CHECK(count("MBF installation hold ends id=0") == 1);
    CHECK(count("at the time limit") == 0);
    CHECK(count("MBF installation started id=0 slot=1") == 1);
    CHECK(status_text(f).empty());
    CHECK(flushes == 0);

    // Only the started order stops. The next one waits for machine replacement.
    put(office, 0x11bd, static_cast<B>(1));
    machineWear = 0.5F;
    put(f.object, 0xec8, 0.);
    put(f.object, 0xeb8, .25);
    put(f.object, 0x879, static_cast<B>(0));
    lines.clear();
    tick(2);
    CHECK(count("MBF installation stopped") == 1);
    CHECK(orders(f) == 1);
    tick(3);
    CHECK(count("for machine replacement") == 1);
    CHECK(status_text(f) == L"Waiting for machine replacement.");
    CHECK(flushes == 1);
    CHECK(flushSeconds == 0);
    put(f.object, 0xec8, .5);

    // The time limit. A paused game does not count.
    put(f.world, 0x5cc, 0);
    for (int i = 0; i < 300; ++i)
        tick(3);
    CHECK(count("MBF installation started") == 0);
    put(f.world, 0x5cc, 1);
    for (int i = 0; i < 230; ++i)
        tick(3);
    CHECK(count("MBF installation started") == 0);
    for (int i = 0; i < 15; ++i)
        tick(3);
    CHECK(count("MBF installation hold ends id=0 at the time limit") == 1);
    CHECK(count("MBF installation started") == 1);
    stop();

    // Machine replacement changes to reconstruction only with a queue and a waiting office.
    f.machine_start();
    put(office, 0x11bd, static_cast<B>(0));
    f.link_office(true);
    lines.clear();
    f.start();
    CHECK(builderMachines == 1); // No queue.
    REQUIRE(grid::change(*view(), 1, "test:boiler"));
    f.link_office(false);
    f.start();
    CHECK(builderMachines == 1); // The player button has no office.
    f.link_office(true);
    put(office, 0xe50, 0.9F);
    f.start();
    CHECK(builderMachines == 1); // The office waits only for the machines.
    put(office, 0xe50, 0.3F);
    CHECK(count("Reconstruction goes before") == 0);
    CHECK(f.start().second == repaired());
    CHECK(builderMachines == 0);
    CHECK(count("MBF installation priority id=0") == 1);
}

// Runs in its own process: one priority binding is wrong.
TEST_CASE("A wrong priority binding disables only the priority", "[.nopriority]") {
    static Fixture f;
    INFO(lines);
    f.equipment();
    f.priority_bindings(true);
    mbf::native::start_installation(f.host, true);
    REQUIRE(detour);
    CHECK(count("MBF module construction ready") == 1);
    CHECK(count("MBF native priority disabled") == 1);
    f.add_office();
    REQUIRE(grid::change(*grid::view(f.site, 7, anchor_of(f)), 1, "test:boiler"));
    // A native job still has its turn.
    put(f.object, 0x879, static_cast<B>(1));
    mbf::native::service_installation(1000);
    CHECK(count("MBF installation started") == 0);
    CHECK(orders(f) == 1);
    put(f.object, 0x879, static_cast<B>(0));
    mbf::native::service_installation(2000);
    CHECK(count("MBF installation started") == 1);
    f.machine_start();
    f.link_office(true);
    f.start();
    CHECK(builderMachines == 1);
    // The machine wear function is not verified. The framework does not call it.
    jump(0x1c31b0, &native_machine_wear);
    machineWear = 1;
    kind = 19;
    lines.clear();
    CHECK(f.preview(1).second == vanilla);
    CHECK(f.preview(1).first == 5);
    CHECK(machineReads == 0);
    CHECK(count("machine wear binding unavailable") == 1);
    CHECK(count("\n") == 1);
}

// Runs in its own process: it changes the maintenance setting.
TEST_CASE("The game gives the state of a material of another mod", "[.materials]") {
    static Fixture f;
    INFO(lines);
    f.equipment();
    f.host.configString = [](const char*, const char* section, const char*, char* out, int size,
                             const char* fallback) {
        const auto* value =
            std::strcmp(section, "ModuleInstallation") == 0 ? "workdays:8,steel:2,wood:1" : fallback;
        return std::snprintf(out, static_cast<size_t>(size), "%s", value);
    };
    mbf::native::set_delivery(nullptr);
    mbf::native::start_installation(f.host, true);
    REQUIRE(detour);
    const auto anchor = mbf::native::building_anchor(f.object, "plant", 7);
    const auto view = [&] { return grid::view(f.site, 7, anchor); };
    const auto choice = [&] { return view()->groups.at(0).cells.at(1).choices.at(0); };
    CHECK(choice().available);
    CHECK(choice().requirements.at(2) == L"Wood 1 t (no delivery)");
    mbf::native::set_delivery([](const char* name) -> int { return std::strcmp(name, "wood") == 0 ? 1 : 0; });
    mbf::resources::forget();
    CHECK(mbf::resources::supply("wood") == mbf::resources::Supply::delivered);
    woodLookups = 0;
    CHECK(mbf::resources::supply("wood") == mbf::resources::Supply::delivered);
    CHECK(woodLookups == 0);
    REQUIRE(grid::change(*view(), 1, "test:boiler"));

    // The mod of the material is gone. The saved order waits with one log line.
    noWood = true;
    mbf::resources::forget();
    lines.clear();
    woodLookups = 0;
    for (uint64_t now = 1000; now <= 9000; now += 1000)
        mbf::native::service_installation(now);
    CHECK(count("MBF installation waits, unknown material module=test:boiler id=0") == 1);
    CHECK(count("\n") == 1);
    CHECK(woodLookups == 1);
    CHECK(grid::installation(f.site)->phase == grid::InstallPhase::queued);
    CHECK(std::wstring_view(mbf::native::queue_status(f.site, f.object)) ==
          L"Unknown material. Cancel the order.");

    noWood = false;
    mbf::resources::forget();
    mbf::native::service_installation(10000);
    CHECK(count("MBF installation started") == 1);

    // Without a world, the game gets no question.
    put(f.world, 0xc368, uintptr_t{});
    mbf::resources::forget();
    noWood = true;
    woodLookups = 0;
    CHECK(mbf::resources::supply("wood") == mbf::resources::Supply::delivered);
    CHECK(woodLookups == 0);
}

// Runs in its own process: the recipe has a material of another mod.
TEST_CASE("A repair leaves out a material without delivery", "[.undelivered]") {
    static Fixture f;
    INFO(lines);
    f.equipment();
    f.host.configString = [](const char*, const char* section, const char*, char* out, int size,
                             const char* fallback) {
        const auto* value =
            std::strcmp(section, "ModuleInstallation") == 0 ? "workdays:8,steel:2,wood:1" : fallback;
        return std::snprintf(out, static_cast<size_t>(size), "%s", value);
    };
    mbf::native::set_delivery(nullptr);
    mbf::native::start_repair_bill(f.host);
    REQUIRE(detour);
    const auto required = [&](const auto& data) {
        float tonnes{};
        for (const auto& item : f.preview().second)
            if (item.resource == reinterpret_cast<uintptr_t>(data.data()))
                tonnes += item.required;
        return tonnes;
    };
    const auto steelNative = [&] {
        float tonnes{};
        for (const auto& item : vanilla)
            if (item.resource == reinterpret_cast<uintptr_t>(steel.data()))
                tonnes += item.required;
        return tonnes;
    }();
    CHECK(required(wood) == 0);
    CHECK(required(steel) == steelNative + .25F);

    mbf::native::set_delivery([](const char*) -> int { return 1; });
    CHECK(required(wood) == .125F);
    CHECK(required(steel) == steelNative + .25F);

    noWood = true;
    mbf::resources::forget();
    CHECK(required(wood) == 0);
    CHECK(required(steel) == steelNative + .25F);
    CHECK(lines.find("resource lookup failed") == std::string::npos);
}

TEST_CASE("Without maintenance the existing orders complete without cost", "[.free]") {
    static Fixture f;
    static const void* hidden{};
    INFO(lines);
    f.equipment();
    CHECK_FALSE(mbf::native::maintenance_off()); // No host.
    mbf::native::start_installation(f.host, true);
    REQUIRE(detour);
    f.host.readablePtr = [](const void* p, size_t) { return p && p != hidden ? 1 : 0; };
    const auto anchor = anchor_of(f);
    const auto view = [&] { return grid::view(f.site, 7, anchor); };
    uint64_t now = 1000;
    const auto tick = [&](uint64_t step = 500) { mbf::native::service_installation(now += step); };
    const auto run = [&](int ticks) {
        for (int i = 0; i < ticks; ++i)
            tick();
    };
    const auto maintenance = [&](int value) { put(f.world, 0x5e4, value); };
    const auto queued = [&] {
        REQUIRE(grid::change(*view(), 1, "test:boiler"));
        REQUIRE(orders(f) == 1);
        lines.clear();
    };
    const auto remove = [&] {
        maintenance(1);
        tick();
        REQUIRE(grid::change(*view(), 1, {}));
        lines.clear();
    };
    const char* completed = "MBF installation completed free, maintenance off module=test:boiler id=0";

    // A field that cannot be read is not "off".
    maintenance(0);
    CHECK(mbf::native::maintenance_off());
    CHECK_FALSE(mbf::native::construction_requested());
    CHECK(mbf::native::construction_enabled());
    hidden = f.world + 0x5e4;
    CHECK_FALSE(mbf::native::maintenance_off());
    CHECK(mbf::native::construction_requested());
    hidden = nullptr;
    maintenance(1);

    // A queued order completes only after 2000 ms without maintenance. An interruption starts again.
    queued();
    maintenance(0);
    CHECK(status_text(f).empty());
    CHECK(mbf::native::construction_refusal(f.object) == nullptr);
    run(4); // 1500 ms.
    CHECK(count(completed) == 0);
    maintenance(1);
    put(f.object, 0x604, 0.5F); // The order cannot start.
    tick();
    put(f.object, 0x604, 1.0F);
    maintenance(0);
    run(4);
    CHECK(count(completed) == 0);
    // A long gap between the samples also starts again.
    tick(5000);
    CHECK(count(completed) == 0);
    run(3);
    CHECK(count(completed) == 0);
    tick();
    CHECK(count(completed) == 1);
    CHECK(count("MBF installation started") == 0);
    CHECK(count("lost") == 0);
    tick();
    CHECK(orders(f) == 0);
    REQUIRE(view()->groups[0].cells[1].installed);

    // Each new change is immediate.
    REQUIRE(grid::change(*view(), 1, {}));
    REQUIRE(grid::change(*view(), 1, "test:boiler"));
    CHECK(orders(f) == 0);
    remove();

    // A busy building waits.
    queued();
    maintenance(0);
    put(f.object, 0x879, static_cast<B>(1));
    run(8);
    put(f.object, 0x879, static_cast<B>(0));
    put(f.object, 0xea8, static_cast<B>(1));
    run(2);
    put(f.object, 0xea8, static_cast<B>(0));
    put(f.object, 0x604, 0.5F);
    run(2);
    CHECK(count(completed) == 0);
    CHECK(orders(f) == 1);
    put(f.object, 0x604, 1.0F);
    tick();
    CHECK(count(completed) == 1);
    tick();
    CHECK(orders(f) == 0);
    remove();

    // The game releases the job of an active order. The order is not lost.
    queued();
    tick();
    REQUIRE(count("MBF installation started") == 1);
    maintenance(0);
    run(6);
    CHECK(count(completed) == 0); // The job is still active.
    maintenance(1);
    tick();
    maintenance(0);
    put(f.object, 0x879, static_cast<B>(0));
    run(4);
    CHECK(count(completed) == 0);
    CHECK(orders(f) == 1);
    tick();
    CHECK(count(completed) == 1);
    CHECK(count("lost") == 0);
    CHECK(count("MBF installation stopped") == 0);
    tick();
    CHECK(orders(f) == 0);
    remove();

    // With maintenance, a released job is a lost order.
    queued();
    tick();
    REQUIRE(count("MBF installation started") == 1);
    put(f.object, 0x879, static_cast<B>(0));
    tick();
    CHECK(count("MBF installation lost") == 1);
    CHECK(orders(f) == 0);
}
