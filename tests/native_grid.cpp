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
    frame(360, 119);
    CHECK(shown(L"Remove Boiler?"));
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
    REQUIRE(grid::view(site, 70)->groups[0].cells[0].installed);
    frame(118, 40);
    frame(200, 119);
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
    releaseCall();
    for (auto nameToRemove :
         {"header.bin", "buildings.bin", "buildings_game.bin", "vehicles.bin", "ModularFramework.inventory"})
        fs::remove(slotPath / nameToRemove);
    fs::remove(slotPath);
}
