#include "equipment.hpp"
#include "native_section.hpp"
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <imgui.h>
#include <tesmio_api.h>
#include <vector>
#include <windows.h>
namespace mbf::native {
void start_inventory(const TsmHost&);
void start_removal(const TsmHost&);
} // namespace mbf::native
namespace {
using namespace mbf;
using namespace mbf::native;
namespace fs = std::filesystem;
using BoundaryCall = void (*)();
using SaveCall = void (*)(Byte*);
BoundaryCall loadCall{}, importCall{}, releaseCall{}, afterImport{};
SaveCall saveCall{};
fs::path slotPath;
int loadCount{}, releaseCount{}, saveCount{};
void saved(Byte*) {
    for (auto name : {"header.bin", "buildings.bin", "buildings_game.bin", "vehicles.bin"})
        std::ofstream(slotPath / name, std::ios::binary) << "synthetic native save";
    ++saveCount;
}
void loaded() {
    ++loadCount;
}
void initialized() {
    importCall();
    if (afterImport)
        afterImport();
}
void released() {
    ++releaseCount;
}
template <class T> void put(Byte* at, T value) {
    std::memcpy(at, &value, sizeof(value));
}
void redirect(Byte* at, void* fn) {
    std::memset(at, 0x90, 19);
    at[0] = 0xff;
    at[1] = 0x25;
    put(at + 2, 0u);
    put(at + 6, fn);
}
int install(void* target, void* replacement, void** original, const Byte*, size_t length, const char*) {
    if (length != 14)
        return 0;
    std::memcpy(original, static_cast<Byte*>(target) + 6, sizeof(void*));
    if (*original == reinterpret_cast<void*>(&saved))
        saveCall = reinterpret_cast<SaveCall>(replacement);
    else if (*original == reinterpret_cast<void*>(&loaded))
        importCall = reinterpret_cast<BoundaryCall>(replacement);
    else if (*original == reinterpret_cast<void*>(&initialized))
        loadCall = reinterpret_cast<BoundaryCall>(replacement);
    else
        releaseCall = reinterpret_cast<BoundaryCall>(replacement);
    return 1;
}
std::string messages;
void quiet(const char* format, ...) {
    char buffer[1024]{};
    va_list args;
    va_start(args, format);
    std::vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    messages += buffer;
}
float mx{}, my{}, cx{}, cy{}, w{}, h{};
std::vector<std::wstring> labels;
void print(void*, void*, float x, float, unsigned, const wchar_t* format, ...) {
    va_list args;
    va_start(args, format);
    labels.emplace_back(va_arg(args, const wchar_t*));
    va_end(args);
    if (labels.back() == L"Remove")
        CHECK(x + 37 == cx);
    if (labels.back() == L"Cancel")
        CHECK(x + 31 == cx);
}
void setPosition(void*, const float* pos) {
    cx = pos[0];
    cy = pos[1];
}
void dimensions(void*, float width, float height) {
    w = width;
    h = height;
}
bool hit(void*, const void*, float, float) {
    return std::abs(mx - cx) < w / 2 && std::abs(my - cy) < h / 2;
}
bool shown(std::wstring_view value) {
    return std::find(labels.begin(), labels.end(), value) != labels.end();
}
} // namespace

TEST_CASE("Mock native calls draw cells, confirm removal, and recover the same saved slot") {
    static TsmHost host{};
    std::vector<Byte> image(0xae9000);
    auto* base = image.data();
    host.exeBase = base;
    host.exeSize = image.size();
    host.log = quiet;
    host.structSize = sizeof(host);
    host.configString = [](const char*, const char*, const char* key, char* out, int size,
                           const char* fallback) {
        return std::snprintf(out, static_cast<size_t>(size), "%s",
                             std::strcmp(key, "mock:boost") == 0 ? "waste_steel:0.25,waste_other:0.5"
                                                                 : fallback);
    };
    configure_removal(host);
    start_removal(host);
    host.readablePtr = [](const void*, size_t) { return 1; };
    host.installInlineHook = install;
    redirect(base + 0x2b08c0, reinterpret_cast<void*>(&released));
    redirect(base + 0x450f50, reinterpret_cast<void*>(&saved));
    redirect(base + 0x2a83e0, reinterpret_cast<void*>(&initialized));
    redirect(base + 0x455300, reinterpret_cast<void*>(&loaded));
    start_inventory(host);
    REQUIRE(saveCall);
    REQUIRE(loadCall);
    REQUIRE(importCall);
    REQUIRE(releaseCall);
    const auto& api = equipment_service();
    const MbfEquipment part{sizeof(MbfEquipment), "mock:boiler", "mock:heat", 1};
    REQUIRE(api.registerEquipment(&part) == MBF_OK);
    const MbfEquipment extra{sizeof(MbfEquipment), "mock:boost", part.category, 1};
    REQUIRE(api.registerEquipment(&extra) == MBF_OK);
    const MbfBuildingGroup groups[]{{part.category, "Boilers", 2, 1, part.id},
                                    {"mock:aux", "Auxiliary", 1, 0, nullptr}};
    const MbfBuildingProfile spec{sizeof(MbfBuildingProfile), 70, "mock_plant", 2, groups};
    const MbfGridPart options[]{{part.id, "Boiler", "Supplies heat.", nullptr, 2},
                                {extra.id, "Boost", "More heat.", nullptr, 1}};
    MbfInstallation details[]{
        {part.id, {"Steel  1 t", nullptr}, "Boiler slot", nullptr, {"Heat  12 GJ/day", nullptr}},
        {extra.id, {"Steel  2 t", nullptr}, "Controller", "mock:aux", {"Heat  21 GJ/day", nullptr}}};
    const auto* installer = mbfInstaller(&api);
    REQUIRE(installer);
    REQUIRE(installer->configureInstaller(&spec, options, 2, nullptr, details) == MBF_OK);
    details[0].cost[0] = "Changed";
    auto* world = base + 0xa1ef20;
    const auto name =
        "grid_test_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    wchar_t path[MAX_PATH]{};
    REQUIRE(GetModuleFileNameW(nullptr, path, MAX_PATH) != 0);
    slotPath = fs::path(path).parent_path() / "media_soviet" / "save" / name;
    REQUIRE(fs::create_directories(slotPath));
    const auto relative = "save/" + name;
    std::memcpy(world + 0xa20, relative.c_str(), relative.size() + 1);
    Byte building[0x610]{}, definition[0x380]{};
    Byte* list[135]{};
    list[133] = building;
    put(world + 0x11bb8, list);
    put(world + 0x11bc0, list + 135);
    put(building, 133u);
    put(building + 0x604, 1.F);
    put(building + 0x35c, 1.F);
    put(building + 0x318, definition);
    put(definition + 0x368, 70u);
    std::memcpy(definition, "mock_plant", 11);
    Byte window[0x700]{}, context[0xc000]{}, vtable[0x100]{}, texture[16]{};
    put(texture, vtable);
    put(
        vtable + 0x70, +[](void*, unsigned, void*) {});
    for (auto off : {0xb058, 0xb078, 0xb500, 0xb508})
        put(context + off, texture);
    put(base + 0x8b1940, setPosition);
    put(base + 0x8b1948, dimensions);
    put(
        base + 0x8b1908, +[](void*, void* p) { return p; });
    put(base + 0x8b18f0, hit);
    put(
        base + 0x8b1938, +[](void*, const void*) {});
    put(
        base + 0x8b1900, +[](void*, float, float, float, float, float, bool) {});
    window[0x20] = 1;
    const grid::Site site{"mock_plant", 0, 0};
    WindowState state;
    auto frame = [&](float x, float y, bool press = true) {
        labels.clear();
        mx = x;
        my = y;
        base[0xa9ef51] = press;
        const auto model = grid::view(site, 70);
        REQUIRE(model);
        Controls controls{print, nullptr, nullptr, base, model.get()};
        float top = 0;
        draw_grid(controls, context, window, state, 0, top, 1);
        CHECK(top == (model->blocked ? 54 : 196));
    };
    frame(0, 0, false);
    CHECK(shown(L"Auxiliary    1 of 1 slots free"));
    frame(50, 56, false);
    CHECK_FALSE(shown(L"Auxiliary    1 of 1 slots free"));
    CHECK(shown(L"Supplies heat."));
    auto* gui = ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.DisplaySize = {960, 640};
    io.IniFilename = nullptr;
    io.Fonts->AddFontDefaultVector();
    unsigned char* atlas{};
    int width{}, height{};
    io.Fonts->GetTexDataAsRGBA32(&atlas, &width, &height);
    auto render = [&](float x, float y, bool down) {
        io.AddMousePosEvent(x, y);
        io.AddMouseButtonEvent(0, down);
        ImGui::NewFrame();
        draw_installer();
        ImGui::Render();
    };
    auto click = [&](float x, float y) {
        render(x, y, false);
        render(x, y, true);
        render(x, y, false);
    };
    frame(205, 59);
    REQUIRE(installer_open());
    frame(118, 40);
    CHECK(state.selected == -1);
    CHECK(shown(L"Boilers    1 of 2 slots free"));
    CHECK_FALSE(shown(L"Install a module"));
    render(0, 0, false);
    CHECK(ImGui::GetDrawData()->TotalVtxCount > 0);
    // No building draw calls between selecting a blocked entry and cancelling.
    click(100, 280);
    click(840, 584);
    CHECK(installer_open());
    CHECK_FALSE(grid::view(site, 70)->groups[0].cells[1].installed);
    put(world + 0x5e0, 1);
    const auto boost = grid::view(site, 70)->groups[0].cells[1].choices.at(1);
    REQUIRE(boost.id == extra.id);
    CHECK(removal_label(boost) == L"Mixed waste  0.75 t");
    put(world + 0x5e0, 0);
    CHECK_FALSE(grid::change(*grid::view(site, 70), 1, extra.id));
    click(680, 584);
    REQUIRE_FALSE(installer_open());
    frame(205, 59);
    click(840, 584);
    CHECK_FALSE(installer_open());

    REQUIRE(grid::view(site, 70)->groups[0].cells[1].installed);
    frame(118, 40);
    // The module has replacement choices. The title is its name, and the popup has three buttons.
    frame(426, 119);
    CHECK(shown(L"Boiler"));
    CHECK(shown(L"Replace"));
    CHECK_FALSE(shown(L"Remove Boiler?"));
    CHECK(shown(L"No waste. Management off."));
    put(world + 0x5e0, 2);
    const auto model = grid::view(site, 70);
    CHECK(removal_label(*model->groups[0].cells[0].installed) == L"Mixed waste  0.1 t");
    REQUIRE(model->groups[0].cells[1].installed->id == part.id);
    CHECK_FALSE(grid::change(*model, 0, {}));
    CHECK(grid::current(*model));
    put(world + 0x5e0, 0);
    CHECK(shown(L"Remove"));
    CHECK(shown(L"Cancel"));
    // 'Replace' opens the window of the cell. All choices are blocked, and it shows the reasons.
    frame(118, 40);
    frame(198, 119);
    REQUIRE(installer_open());
    CHECK(state.selected == -1);
    render(0, 0, false);
    click(840, 584);
    CHECK(installer_open());
    click(680, 584);
    REQUIRE_FALSE(installer_open());
    CHECK_FALSE(state.error);
    REQUIRE(grid::view(site, 70)->groups[0].cells[0].installed);
    frame(118, 40);
    frame(312, 119);
    REQUIRE_FALSE(grid::view(site, 70)->groups[0].cells[0].installed);
    CHECK(messages.find("removal without waste module=mock:boiler management=off") != std::string::npos);
    frame(66, 59);
    REQUIRE(installer_open());
    io.DisplaySize = {1920, 1080};
    render(0, 0, false);
    click(1390, 263);
    CHECK_FALSE(installer_open());
    frame(66, 59);
    REQUIRE(installer_open());
    saveCall(world);
    REQUIRE(saveCount == 1);
    REQUIRE(fs::exists(slotPath / "ModularFramework.inventory"));
    releaseCall();
    REQUIRE(releaseCount == 1);
    render(0, 0, false);
    CHECK_FALSE(installer_open());
    ImGui::DestroyContext(gui);
    // The real load returned 0xFFE8E8E8 at import and the saved ID after initialization.
    static Byte* loadingBuilding{};
    loadingBuilding = building;
    put(building, 0xffe8e8e8u);
    messages.clear();
    afterImport = [] {
        const grid::Site loadingSite{"mock_plant", 0, 0};
        CHECK(grid::view(loadingSite, 70)->blocked);
        CHECK_THROWS(grid::capture({}));
        CHECK(messages.find("inventory deferred") != std::string::npos);
        CHECK(messages.find("inventory scan") == std::string::npos);
        put(loadingBuilding, 0x00ffffffu);
    };
    loadCall();
    afterImport = nullptr;
    REQUIRE(loadCount == 1);
    REQUIRE(grid::view(site, 70)->reason == grid::Block::waiting);
    CHECK_THROWS(grid::capture({}));
    CHECK(messages.find("waiting for building IDs") != std::string::npos);
    const auto now = GetTickCount64() + 200;
    retry_inventory(now);
    CHECK(grid::view(site, 70)->reason == grid::Block::waiting);
    CHECK(messages.find("inventory rejected") == std::string::npos);
    put(building, 133u);
    retry_inventory(now + 1);
    CHECK(grid::view(site, 70)->reason == grid::Block::waiting);
    retry_inventory(now + 101);
    REQUIRE(messages.find("inventory loaded") != std::string::npos);
    const auto revision = grid::view(site, 70)->revision;
    retry_inventory(now + 301);
    CHECK(grid::view(site, 70)->revision == revision);
    const auto restored = grid::view(site, 70);
    REQUIRE_FALSE(restored->blocked);
    CHECK_FALSE(restored->groups[0].cells[0].installed);
    CHECK(restored->groups[0].cells[1].installed);
    messages.clear();
    put(building, 0xffe8e8e8u);
    loadCall();
    REQUIRE(grid::view(site, 70)->reason == grid::Block::waiting);
    releaseCall();
    put(building, 133u);
    retry_inventory(now + 501);
    CHECK(messages.find("inventory loaded") == std::string::npos);
    CHECK(grid::view(site, 70)->groups[0].cells[0].installed);
    put(world + 0x11bc0, list);
    loadCall();
    REQUIRE(grid::view(site, 70)->reason == grid::Block::waiting);
    put(world + 0x11bc0, list + 135);
    afterImport = releaseCall;
    loadCall();
    afterImport = nullptr;
    CHECK(messages.find("inventory loaded") == std::string::npos);
    CHECK(grid::view(site, 70)->groups[0].cells[0].installed);
    messages.clear();
    put(building + 0x604, 0.F);
    loadCall();
    CHECK(grid::view(site, 70)->reason == grid::Block::building);
    CHECK(messages.find("incomplete=1") != std::string::npos);
    CHECK(messages.find("liveExample=none") != std::string::npos);
    messages.clear();
    put(building + 0x604, 1.F);
    list[133] = nullptr;
    list[134] = building;
    put(building, 134u);
    loadCall();
    CHECK(grid::view(site, 70)->reason == grid::Block::building);
    CHECK(messages.find("Saved=mock_plant|70|133|") != std::string::npos);
    CHECK(messages.find("liveExample=mock_plant|70|134|") != std::string::npos);
    list[134] = nullptr;
    list[133] = building;
    put(building, 133u);
    loadCall();
    CHECK_FALSE(grid::view(site, 70)->blocked);
    CHECK(grid::view(site, 70)->groups[0].cells[1].installed);
    std::ofstream(slotPath / "header.bin") << "different";
    loadCall();
    CHECK(grid::view(site, 70)->reason == grid::Block::snapshot);
    frame(0, 0, false);
    CHECK(shown(L"Inventory does not match this save."));
    CHECK_THROWS(grid::capture({}));
    std::ofstream(slotPath / "ModularFramework.inventory") << "invalid";
    loadCall();
    CHECK(grid::view(site, 70)->reason == grid::Block::file);
    fs::remove(slotPath / "ModularFramework.inventory");
    loadCall();
    CHECK_FALSE(grid::view(site, 70)->blocked);
    // Reload through the temporary folder, with the release and initialization of the world between.
    const auto saveFolder = slotPath;
    slotPath = saveFolder.parent_path().parent_path() / "terrain_reload";
    fs::create_directories(slotPath);
    const auto nativePath = [&](std::string_view value) {
        std::memcpy(world + 0xa20, value.data(), value.size());
        world[0xa20 + value.size()] = 0;
    };
    const auto reload = [&] {
        messages.clear();
        loadCall();
        retry_inventory(GetTickCount64() + 1000);
    };
    nativePath("terrain_reload");
    // A change from the initial state shows that the load restores the kept inventory.
    REQUIRE(grid::change(*grid::view(site, 70), 0, {}));
    saveCall(world);
    CHECK(messages.find("inventory kept for reload") != std::string::npos);
    CHECK_FALSE(fs::exists(slotPath / "ModularFramework.inventory"));
    releaseCall();
    reload();
    CHECK_FALSE(grid::view(site, 70)->blocked);
    CHECK_FALSE(grid::view(site, 70)->groups[0].cells[0].installed);
    // One save serves one load. A blocked grid keeps nothing for the next one.
    reload();
    CHECK(grid::view(site, 70)->reason == grid::Block::file);
    messages.clear();
    saveCall(world);
    CHECK(messages.find("capture refused") != std::string::npos);
    reload();
    CHECK(grid::view(site, 70)->reason == grid::Block::file);
    // Files of a different world in the same folder, and a load from a different folder.
    grid::clear();
    saveCall(world);
    std::ofstream(slotPath / "header.bin") << "extracted archive";
    reload();
    CHECK(grid::view(site, 70)->reason == grid::Block::file);
    grid::clear();
    saveCall(world);
    nativePath("terrainblank");
    reload();
    nativePath("terrain_reload");
    reload();
    CHECK(grid::view(site, 70)->reason == grid::Block::file);
    // A new republic without buildings does not wait.
    grid::clear();
    put(world + 0x11bc0, list);
    saveCall(world);
    reload();
    CHECK(messages.find("inventory loaded") != std::string::npos);
    CHECK_FALSE(grid::view(site, 70)->blocked);
    put(world + 0x11bc0, list + 135);
    // A new game on a map has an empty inventory that accepts changes. The default module shows it.
    REQUIRE(grid::change(*grid::view(site, 70), 0, {}));
    nativePath("campaign_map");
    reload();
    CHECK(messages.find("inventory new game on map campaign_map") != std::string::npos);
    REQUIRE_FALSE(grid::view(site, 70)->blocked);
    CHECK(grid::view(site, 70)->groups[0].cells[0].installed);
    CHECK(grid::change(*grid::view(site, 70), 0, {}));
    // A map folder with module data stays blocked.
    const auto mapName = name + "_map";
    const auto mapFolder = saveFolder.parent_path().parent_path() / mapName;
    REQUIRE(fs::create_directories(mapFolder));
    std::ofstream(mapFolder / "ModularFramework.inventory") << "unknown";
    nativePath(mapName);
    reload();
    CHECK(grid::view(site, 70)->reason == grid::Block::file);
    CHECK(messages.find(" path=" + mapName) != std::string::npos);
    fs::remove(mapFolder / "ModularFramework.inventory");
    fs::remove(mapFolder);
    // An unknown player data path shows in the log. An empty path stays blocked.
    nativePath("save_cloud/1\t- a");
    reload();
    CHECK(grid::view(site, 70)->reason == grid::Block::file);
    CHECK(messages.find(" path=save_cloud/1?- a") != std::string::npos);
    grid::clear();
    nativePath("");
    reload();
    CHECK(grid::view(site, 70)->reason == grid::Block::file);
    releaseCall();
    for (auto nameToRemove : {"header.bin", "buildings.bin", "buildings_game.bin", "vehicles.bin"})
        fs::remove(slotPath / nameToRemove);
    fs::remove(slotPath);
    slotPath = saveFolder;
    for (auto nameToRemove :
         {"header.bin", "buildings.bin", "buildings_game.bin", "vehicles.bin", "ModularFramework.inventory"})
        fs::remove(slotPath / nameToRemove);
    fs::remove(slotPath);
}

namespace {
alignas(4096) Byte overlayImage[0xae9000];
Byte overlayContext[0x15000], overlayWindow[0x700], overlayBuilding[0x1000];
int windowsOpened{};
bool overlayJob{true};
struct Text {
    std::wstring value;
    float x, y;
};
std::vector<Text> texts;
void overlayPrint(void*, void*, float x, float y, unsigned, const wchar_t* format, ...) {
    va_list args;
    va_start(args, format);
    texts.push_back({va_arg(args, const wchar_t*), x, y});
    va_end(args);
}
bool fundingJob(Byte*, Byte*) {
    return overlayJob;
}
void* openWindow(Byte*, int, Byte*, int, int, int, int, const wchar_t*, Byte*) {
    ++windowsOpened;
    return nullptr;
}
void playSound(Byte*, const char*, bool) {}
const wchar_t* overlayLabel(void*, int) {
    return L"Window";
}
template <class Fn> void jump(size_t at, Fn target) {
    const Byte code[]{0xff, 0x25, 0, 0, 0, 0};
    std::memcpy(overlayImage + at, code, sizeof(code));
    put(overlayImage + at + 6, target);
}
} // namespace

TEST_CASE("The order overlay covers only the ordered cells and opens the window") {
    DWORD old{};
    REQUIRE(VirtualProtect(overlayImage, sizeof(overlayImage), PAGE_EXECUTE_READWRITE, &old));
    auto* base = overlayImage;
    static TsmHost host{};
    host.exeBase = base;
    host.exeSize = sizeof(overlayImage);
    host.log = quiet;
    host.readablePtr = [](const void*, size_t) { return 1; };
    constexpr Byte active[]{0x48, 0x8b, 0xd6, 0xe8, 0x61, 0x01, 0xa1, 0xff, 0x44, 0x0f, 0xb6, 0xf0};
    constexpr Byte opening[]{0xe8, 0x9d, 0x02, 0xc7, 0xff, 0x4c, 0x89, 0x7c, 0x24, 0x40, 0x4c, 0x89, 0x74,
                             0x24, 0x38, 0x44, 0x89, 0x74, 0x24, 0x30, 0xc7, 0x44, 0x24, 0x28, 0x21, 0x00,
                             0x00, 0x00, 0x44, 0x89, 0x74, 0x24, 0x20, 0x45, 0x33, 0xc9, 0x4c, 0x8b, 0xc6,
                             0x41, 0x8d, 0x51, 0x02, 0x48, 0x8b, 0xcf, 0xe8, 0xff, 0x16, 0xf7, 0xff};
    std::memcpy(base + 0x7b28d7, active, sizeof(active));
    std::memcpy(base + 0x7b2bbe, opening, sizeof(opening));
    jump(0x1c2a40, &fundingJob);
    jump(0x7242f0, &openWindow);
    jump(0x422e60, &playSound);
    put(base + 0x8b1930, &overlayLabel);
    start_order_actions(host);

    Byte vtable[0x100]{}, texture[16]{};
    put(texture, vtable);
    put(
        vtable + 0x70, +[](void*, unsigned, void*) {});
    for (auto off : {0xb058, 0xb078, 0xb500, 0xb508})
        put(overlayContext + off, texture);
    put(base + 0x8b1940, setPosition);
    put(base + 0x8b1948, dimensions);
    put(
        base + 0x8b1908, +[](void*, void* p) { return p; });
    put(base + 0x8b18f0, hit);
    put(
        base + 0x8b1938, +[](void*, const void*) {});
    put(
        base + 0x8b1900, +[](void*, float, float, float, float, float, bool) {});
    overlayWindow[0x20] = 1;
    put(overlayContext + 0x5e4, 1);
    overlayBuilding[0xeb2] = 1;

    const auto& api = equipment_service();
    const MbfEquipment single{sizeof(MbfEquipment), "over:a", "over:unit", 1};
    const MbfEquipment wide{sizeof(MbfEquipment), "over:big", "over:unit", 2};
    REQUIRE(api.registerEquipment(&single) == MBF_OK);
    REQUIRE(api.registerEquipment(&wide) == MBF_OK);
    const MbfBuildingGroup group{"over:unit", "Units", 3, 0, nullptr};
    const MbfBuildingProfile spec{sizeof(MbfBuildingProfile), 7, "overlay_plant", 1, &group};
    const MbfGridPart options[]{{single.id, "Small", "Small.", nullptr, 3},
                                {wide.id, "Big", "Big.", nullptr, 3}};
    REQUIRE(mbfGrid(&api)->configure(&spec, options, 2, nullptr) == MBF_OK);
    grid::clear();
    grid::set_recipe_reader([](const char*) { return std::string("workdays:1"); });
    grid::enable_installation(true, true);
    const grid::Site site{"overlay_plant", 1, 1}, other{"overlay_plant", 2, 2};
    const auto view = [&] { return grid::view(site, 7, "overlay"); };
    REQUIRE(grid::change(*view(), 1, wide.id));
    CHECK(view()->queue.at(0).slot == 1);
    CHECK(view()->queue.at(0).slots == 2);

    WindowState state;
    // The order line is above the group heading. The cells start at 52.
    constexpr float emptyCell = 66, first = 206, second = 346, middle = 85;
    float at = middle;
    const auto frame = [&](float x, const grid::View& model, const Byte* ordered = overlayBuilding,
                           bool press = true) {
        texts.clear();
        std::memset(overlayContext + 0xd640, 0, 0x100);
        mx = x;
        my = at;
        base[0xa9ef51] = press;
        windowsOpened = 0;
        const Controls controls{overlayPrint, nullptr, nullptr, base, &model, nullptr, ordered};
        float height = 0;
        draw_grid(controls, overlayContext, overlayWindow, state, 0, height, 1);
        return height;
    };
    const auto labelled = [&](std::wstring_view value) {
        std::vector<std::pair<float, float>> at;
        for (const auto& text : texts)
            if (text.value == value)
                at.emplace_back(text.x, text.y);
        return at;
    };
    const auto tip = [] { return std::wstring(reinterpret_cast<const wchar_t*>(overlayContext + 0xd640)); };

    // A queued order. The section does not pass the building, and the overlay does not react.
    for (const Byte* ordered :
         {static_cast<const Byte*>(nullptr), static_cast<const Byte*>(overlayBuilding)}) {
        frame(first, *view(), ordered);
        CHECK(labelled(L"Queued 1") == std::vector<std::pair<float, float>>{{161.F, 93.F}, {301.F, 93.F}});
        CHECK(labelled(L"1 waiting.").size() == 1);
        CHECK(labelled(L"In progress").empty());
        CHECK(windowsOpened == 0);
        CHECK(tip().empty());
    }

    // The cancel icon of a waiting order opens the popup. 'Keep' closes it.
    constexpr float cancelIcon = 140 + 118, iconLine = 66;
    const auto press = [&](std::wstring_view label, const grid::View& shown) {
        frame(0, shown, overlayBuilding, false);
        const auto found = labelled(label);
        REQUIRE(found.size() == 1);
        at = found[0].second + 8;
        frame(found[0].first + 20, shown);
        at = middle;
    };
    const auto ask = [&] {
        at = iconLine;
        frame(cancelIcon, *view());
        at = middle;
        CHECK(state.cancel == view()->queue.at(0).generation);
    };
    ask();
    frame(0, *view(), overlayBuilding, false);
    CHECK(labelled(L"Cancel the order for Big?").size() == 1);
    press(L"Keep", *view());
    CHECK(state.cancel == 0);
    CHECK(view()->queue.size() == 1);
    ask();
    press(L"Cancel order", *view());
    CHECK(view()->queue.empty());
    REQUIRE(grid::change(*view(), 1, wide.id));

    // A popup does not act on a different order.
    ask();
    const auto stale = state.cancel;
    REQUIRE(grid::cancel(site, stale));
    REQUIRE(grid::change(*view(), 1, wide.id));
    frame(0, *view(), overlayBuilding, false);
    CHECK(state.cancel == 0);
    CHECK(labelled(L"Cancel order").empty());

    REQUIRE(grid::transition(*grid::installation(site), grid::InstallPhase::active));
    const auto model = view();
    const float height = frame(0, *model, overlayBuilding, false);
    CHECK(labelled(L"In progress") == std::vector<std::pair<float, float>>{{150.F, 93.F}, {290.F, 93.F}});
    auto plain = *model;
    plain.queue.at(0).slot = -1;
    CHECK(frame(0, plain) == height);
    CHECK(labelled(L"In progress").empty());

    for (const float x : {first, second}) {
        frame(x, *model);
        CHECK(windowsOpened == 1);
        CHECK(tip() == L"Window");
    }
    frame(first, *model, overlayBuilding, false);
    CHECK(windowsOpened == 0);
    // A free cell stays open for the queue.
    frame(emptyCell, *model);
    CHECK(windowsOpened == 0);
    CHECK(tip().empty());
    CHECK(installer_open());
    close_installer();
    CHECK(state.selected == -1);
    // No building, or a failed gate.
    frame(first, *model, nullptr);
    CHECK(windowsOpened == 0);
    overlayJob = false;
    frame(first, *model);
    CHECK(windowsOpened == 0);
    CHECK(tip().empty());
    overlayJob = true;

    const auto unordered = grid::view(other, 7, "other");
    REQUIRE(open_installer(nullptr, *unordered, 0));
    frame(first, *model);
    CHECK(windowsOpened == 0);
    CHECK(tip().empty());
    close_installer();
    frame(first, *model);
    CHECK(windowsOpened == 1);

    // A module that another module requires has no Remove button.
    const MbfEquipment follow{sizeof(MbfEquipment), "over:follow", "over:unit", 1};
    REQUIRE(api.registerEquipment(&follow) == MBF_OK);
    const MbfBuildingProfile kept{sizeof(MbfBuildingProfile), 7, "kept_plant", 1, &group};
    const MbfGridPart pair[]{{single.id, "Small", "Small.", nullptr, 3},
                             {follow.id, "Follow", "Follow.", nullptr, 3}};
    const MbfInstallation info[]{{single.id, {"Cost", nullptr}, "Slot", nullptr, {"Effect", nullptr}},
                                 {follow.id, {"Cost", nullptr}, "Slot", "over:unit", {"Effect", nullptr}}};
    REQUIRE(mbfInstaller(&api)->configureInstaller(&kept, pair, 2, nullptr, info) == MBF_OK);
    grid::enable_installation(false);
    const grid::Site keptSite{"kept_plant", 3, 3};
    const auto keptView = [&] { return grid::view(keptSite, 7, "kept"); };
    REQUIRE(grid::change(*keptView(), 0, single.id));
    REQUIRE(grid::change(*keptView(), 1, follow.id));
    const auto ask_removal = [&](int cell) {
        frame(0, *keptView(), nullptr, false);
        state.selected = cell;
        frame(0, *keptView(), nullptr, false);
    };
    ask_removal(0);
    // With replacement choices, the title is the name of the module.
    CHECK(labelled(L"Cannot remove Small").empty());
    CHECK(labelled(L"Replace").size() == 1);
    CHECK(labelled(L"Required by Follow").size() == 1);
    CHECK(labelled(L"Remove").empty());
    CHECK(labelled(L"Cancel").empty());
    press(L"Close", *keptView());
    CHECK(state.selected == -1);
    ask_removal(1);
    CHECK(labelled(L"Remove Follow?").empty());
    CHECK(labelled(L"Replace").size() == 1);
    CHECK(labelled(L"Remove").size() == 1);
    CHECK(labelled(L"Cancel").size() == 1);
    state.selected = -1;

    // A replacement through the popup and the window.
    grid::clear();
    grid::enable_installation(false);
    REQUIRE(grid::change(*view(), 0, single.id));
    REQUIRE(grid::change(*view(), 2, single.id));
    grid::enable_installation(true, true);
    auto* gui = ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.DisplaySize = {960, 640};
    io.IniFilename = nullptr;
    io.Fonts->AddFontDefaultVector();
    unsigned char* atlas{};
    int atlasWidth{}, atlasHeight{};
    io.Fonts->GetTexDataAsRGBA32(&atlas, &atlasWidth, &atlasHeight);
    const auto render = [&](float x, float y, bool down) {
        io.AddMousePosEvent(x, y);
        io.AddMouseButtonEvent(0, down);
        ImGui::NewFrame();
        draw_installer();
        ImGui::Render();
    };
    // The card opens the popup, also without the corner icon.
    at = 40;
    frame(40, *view());
    CHECK(state.selected == 0);
    at = middle;
    frame(0, *view(), overlayBuilding, false);
    press(L"Replace", *view());
    REQUIRE(installer_open());
    render(0, 0, false);
    render(840, 584, false);
    render(840, 584, true);
    render(840, 584, false);
    REQUIRE_FALSE(installer_open());
    ImGui::DestroyContext(gui);
    REQUIRE(view()->queue.size() == 1);
    CHECK(view()->queue.at(0).previous == L"Small");
    CHECK(view()->queue.at(0).slots == 2);
    // The overlay covers the installed cell and the cell of the larger module.
    frame(0, *view(), overlayBuilding, false);
    CHECK(labelled(L"Queued 1").size() == 2);
    // Another module can join the queue. Its popup has no 'Remove'.
    state.selected = 2;
    frame(0, *view(), overlayBuilding, false);
    CHECK(labelled(L"Replace").size() == 1);
    CHECK(labelled(L"Remove").empty());
    CHECK(labelled(L"Cancel").size() == 1);
    state.selected = -1;
    REQUIRE(grid::transition(*grid::installation(site), grid::InstallPhase::active));
    frame(0, *view(), overlayBuilding, false);
    CHECK(labelled(L"Replacing Small with Big.").size() == 1);
    CHECK(labelled(L"In progress").size() == 2);

    grid::set_recipe_reader(nullptr);
    grid::enable_installation(false);
    grid::clear();
}

TEST_CASE("Native removal with waste management off needs no bin, recipe or known module") {
    static TsmHost host{};
    std::vector<Byte> image(0xae9000);
    host.exeBase = image.data();
    host.exeSize = image.size();
    host.log = quiet;
    host.structSize = sizeof(host);
    host.configString = [](const char*, const char*, const char*, char* out, int size, const char*) {
        return std::snprintf(out, static_cast<size_t>(size), "invalid");
    };
    start_removal(host);
    const MbfEquipment part{sizeof(MbfEquipment), "mock:scrap", "mock:yard", 1};
    REQUIRE(equipment_service().registerEquipment(&part) == MBF_OK);
    const MbfBuildingGroup group{part.category, "Yard", 1, 0, nullptr};
    const MbfBuildingProfile spec{sizeof(MbfBuildingProfile), 70, "mock_yard", 1, &group};
    const MbfGridPart option{part.id, "Scrap", "Scrap.", nullptr, 1};
    const MbfInstallation info{part.id, {"Cost", nullptr}, "Slot", nullptr, {"Effect", nullptr}};
    const auto* installer = mbfInstaller(&equipment_service());
    REQUIRE(installer);
    REQUIRE(installer->configureInstaller(&spec, &option, 1, nullptr, &info) == MBF_OK);
    grid::link({"mock_yard", 5, 5}, 90, Inventory({Installed{1, part.id, part.category, 1, "Scrap"}}, 1));
    auto* world = image.data() + 0xa1ef20;
    // A known module goes through the recipe and the bin. An unknown module cannot.
    put(world + 0x5e0, 2);
    CHECK_FALSE(grid::deposit_bound(90, part.id));
    CHECK_FALSE(grid::deposit_bound(90, "mock:gone"));
    put(world + 0x5e0, 0);
    CHECK(grid::deposit_bound(90, part.id));
    CHECK(grid::deposit_bound(90, "mock:gone"));
    // A setting that cannot be read is not 'off'.
    host.exeSize = 0;
    CHECK_FALSE(grid::deposit_bound(90, part.id));
    CHECK_FALSE(grid::deposit_bound(90, "mock:gone"));
    grid::set_deposit(nullptr);
    grid::clear();
}
