#include "connection_orders.hpp"
#include "equipment.hpp"
#include "inventory_file.hpp"
#include "library_window.hpp"
#include "native_section.hpp"
#include "native_transformer.hpp"
#include "native_zip.hpp"
#include "overlay_panel.hpp"
#include "save_events.hpp"
#include "save_file_io.hpp"
#include "search_input.hpp"
#include "snapshot_files.hpp"
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <imgui.h>
#include <miniz/miniz.h>
#include <tesmio_api.h>
#include <vector>
#include <windows.h>
namespace mbf::native {
void start_inventory(const TsmHost&);
std::string building_anchor(const Byte*, std::string_view, uint32_t);
void start_removal(const TsmHost&);
} // namespace mbf::native
namespace {
using namespace mbf;
using namespace mbf::native;
namespace fs = std::filesystem;
TEST_CASE("The library closes on a second sidebar press and only covers the pointer inside its window") {
    std::vector<Byte> image(0xae9000);
    TsmHost host{};
    host.exeBase = image.data();
    host.exeSize = image.size();
    host.readablePtr = [](const void*, size_t) { return 1; };
    auto* tip = image.data() + 0xa1ef20 + 0xd640;
    constexpr wchar_t title[] = L"Module Library";
    constexpr wchar_t other[] = L"Module Library settings";
    auto* gui = ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.DisplaySize = {1920, 1080};
    io.IniFilename = nullptr;
    io.Fonts->AddFontDefaultVector();
    unsigned char* atlas{};
    int width{}, height{};
    io.Fonts->GetTexDataAsRGBA32(&atlas, &width, &height);
    ui::PanelMouse mouse;
    std::array<Byte, 0x334> input{};
    const auto frame = [&](float x, float y, bool down, bool hidden = true) {
        input[0x300] = input[0x301] = down;
        mouse.read(input.data(), installer_open());
        CHECK_FALSE(input[0x300]);
        CHECK_FALSE(input[0x301]);
        io.AddMousePosEvent(x, y);
        mouse.submit(io);
        ImGui::NewFrame();
        const bool covered = draw_installer(&host);
        ui::draw_pointer(covered, hidden);
        ImGui::Render();
        return covered;
    };
    REQUIRE(toggle_library(nullptr));
    std::memcpy(tip, title, sizeof(title));
    CHECK_FALSE(frame(25, 830, true)); // The opening press is still down.
    REQUIRE(installer_open());
    CHECK_FALSE(frame(25, 830, false));
    CHECK_FALSE(io.MouseDrawCursor);
    CHECK(frame(960, 550, false));
    CHECK(io.MouseDrawCursor); // No game texture in this test.
    CHECK(frame(960, 550, true, false));
    CHECK_FALSE(io.MouseDrawCursor);
    REQUIRE(installer_open());
    // Dragging out onto the button is not a new press.
    CHECK_FALSE(frame(25, 830, true));
    CHECK_FALSE(frame(25, 830, false));
    REQUIRE(installer_open());
    std::memcpy(tip, other, sizeof(other));
    CHECK_FALSE(frame(25, 830, true));
    CHECK_FALSE(frame(25, 830, false));
    REQUIRE(installer_open());
    std::memcpy(tip, title, sizeof(title));
    host.readablePtr = [](const void*, size_t) { return 0; };
    CHECK_FALSE(library_button_hovered(host));
    host.readablePtr = [](const void*, size_t) { return 1; };
    CHECK_FALSE(frame(25, 830, true));
    CHECK_FALSE(installer_open());
    // Holding the closing click cannot reopen the window or start a game tool.
    input[0x300] = input[0x301] = 1;
    mouse.read(input.data(), false);
    CHECK_FALSE(input[0x300]);
    CHECK_FALSE(input[0x301]);
    mouse.read(input.data(), false);
    input[0x300] = input[0x301] = 1;
    mouse.read(input.data(), false);
    CHECK(input[0x300]);
    CHECK(input[0x301]);
    mouse.reset();
    REQUIRE(toggle_library(nullptr));
    CHECK_FALSE(frame(25, 830, false));
    CHECK(installer_open());
    close_installer();
    ImGui::DestroyContext(gui);
}
TEST_CASE("The library takes editing keys only during search and through their release") {
    ui::SearchInput input;
    std::array<Byte, 768> keys{};
    constexpr int backspace = 14;
    keys[backspace] = keys[backspace + 256] = 1;
    keys[1] = 1;
    input.read(keys.data(), false);
    CHECK(keys[backspace] == 1);
    CHECK(keys[backspace + 256] == 1);
    input.read(keys.data(), true);
    CHECK(keys[1] == 1);
    CHECK_FALSE(keys[backspace]);
    CHECK_FALSE(keys[backspace + 256]);
    keys[backspace + 512] = keys[20] = 1;
    input.read(keys.data(), false);
    CHECK_FALSE(keys[backspace + 512]);
    CHECK(keys[20] == 1);
    keys[backspace] = 1;
    input.read(keys.data(), false);
    CHECK(keys[backspace] == 1);
}
TEST_CASE("The library summarizes a module once across buildings and mirrored profiles") {
    grid::LibraryModule module{"test:heat", L"Heating", L"Controller", 2};
    module.conditions = {L"Needs electricity"};
    auto& plant = module.buildings["heat_plant"];
    plant.part.details = L"Controls the heat supply.";
    plant.part.effects = {L"Fuel use -5%", L""};
    plant.part.requirements = {L"2 workdays", L"Steel 1 t"};
    plant.part.dependency = L"Installed boiler";
    module.buildings["MIRRORZ_heat_plant"] = plant;
    auto& mill = module.buildings["MIRRORZ_mill"];
    mill = plant;
    mill.part.requirements[0] = L"3 workdays";
    const auto summary = summarize(module);
    CHECK(summary.buildingCount == 2);
    CHECK(summary.buildings == L"Heat plant, Mill");
    CHECK(summary.effects == std::vector<std::wstring>{L"Controls the heat supply.", L"Fuel use -5%"});
    CHECK(summary.costs == std::vector<std::wstring>{L"2 workdays, Steel 1 t", L"3 workdays, Steel 1 t"});
    CHECK(summary.requirements ==
          std::vector<std::wstring>{L"2 adjacent free slots", L"Needs electricity", L"Installed boiler"});
    CHECK_FALSE(summary.effectsVary);
    CHECK_FALSE(summary.requirementsVary);
    mill.part.effectSummary = {L"Water use +4%", L"Power -1%", L"Service +2%"};
    const auto automatic = summarize(module);
    CHECK(automatic.effectsVary);
    CHECK(automatic.effects.size() == 5);
    mill.part.effectSummary.clear();
    mill.part.effects[0] = L"Fuel use -10%";
    mill.part.dependency = L"Heat exchanger";
    const auto changed = summarize(module);
    CHECK(changed.effectsVary);
    CHECK(changed.requirementsVary);
    CHECK(changed.effects.size() == 3);
    CHECK(changed.requirements.size() == 4);
}
TEST_CASE("The library combines identical requirement notes and marks different profiles") {
    grid::LibraryModule module{"notes:unit", L"Units", L"Pump", 1};
    module.conditions = {L"Install a motor."};
    auto& first = module.buildings["notes_a"].part;
    first.requirementNotes = {L"Use the lower deck.", L"Keep the inlet clear."};
    auto& second = module.buildings["notes_b"].part;
    second.requirementNotes = first.requirementNotes;
    const auto same = summarize(module);
    CHECK_FALSE(same.requirementsVary);
    CHECK(same.requirements == grid::RequirementNotes{L"1 free slot", L"Install a motor.",
                                                      L"Use the lower deck.", L"Keep the inlet clear."});
    second.requirementNotes[0] = L"Use the upper deck.";
    const auto varied = summarize(module);
    CHECK(varied.requirementsVary);
    CHECK(varied.requirements.size() == 5);
    CHECK(varied.requirements.back() == L"Use the upper deck.");
    CHECK_FALSE(varied.effectsVary);
}

TEST_CASE("The library hides unassigned modules and empty categories and restores them") {
    auto* gui = ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.DisplaySize = {1160, 680};
    io.IniFilename = nullptr;
    io.Fonts->AddFontDefaultVector();
    unsigned char* atlas{};
    int width{}, height{};
    io.Fonts->GetTexDataAsRGBA32(&atlas, &width, &height);
    auto click = [&](LibraryWindow& window, float x, float y) {
        // Let ImGui position the centered window before the first press.
        for (bool down : {false, false, true, false}) {
            io.AddMousePosEvent(x, y);
            io.AddMouseButtonEvent(0, down);
            ImGui::NewFrame();
            CHECK(window.draw());
            ImGui::Render();
        }
    };
    grid::Library data;
    data["a:empty"] = {"a:items", L"Accessories", L"Extra", 1};
    LibraryWindow none(data, true);
    CHECK(none.matches().empty());
    click(none, 53, 593);
    CHECK(none.matches().size() == 1);
    data["b:empty"] = {"b:items", L"Boilers", L"Empty", 1};
    data["b:working"] = {"b:items", L"Boilers", L"Working", 1};
    data["b:working"].buildings["plant"].part.name = L"Working";
    data["c:motor"] = {"c:items", L"Motors", L"Motor", 1};
    data["c:motor"].buildings["mill"].part.name = L"Motor";
    LibraryWindow window(std::move(data));
    CHECK_FALSE(window.hides_empty());
    CHECK(window.matches().size() == 4);
    window.filter(1);
    REQUIRE(window.matches() == std::vector<std::string>{"a:empty"});
    // The selected category disappears. Show all remaining modules.
    click(window, 53, 593);
    CHECK(window.hides_empty());
    CHECK(window.matches() == std::vector<std::string>{"b:working", "c:motor"});
    click(window, 105, 159);
    CHECK(window.matches() == std::vector<std::string>{"b:working"});
    // Boilers stays selected when Accessories returns above it.
    click(window, 53, 593);
    CHECK_FALSE(window.hides_empty());
    CHECK(window.matches() == std::vector<std::string>{"b:empty", "b:working"});
    window.filter(0);
    CHECK(window.matches().size() == 4);
    click(window, 540, 96);
    REQUIRE(window.editing());
    io.AddInputCharactersUTF8("OrK");
    ImGui::NewFrame();
    CHECK(window.draw());
    ImGui::Render();
    CHECK(window.matches() == std::vector<std::string>{"b:working"});
    io.AddInputCharactersUTF8("zzz");
    ImGui::NewFrame();
    CHECK(window.draw());
    ImGui::Render();
    CHECK(window.matches().empty());
    // Rebuild a category while the search has no results.
    window.filter(1);
    click(window, 53, 593);
    CHECK_FALSE(window.editing());
    CHECK(window.hides_empty());
    CHECK(window.matches().empty());
    click(window, 540, 96);
    io.AddKeyEvent(ImGuiMod_Ctrl, true);
    io.AddKeyEvent(ImGuiKey_A, true);
    ImGui::NewFrame();
    CHECK(window.draw());
    ImGui::Render();
    io.AddKeyEvent(ImGuiMod_Ctrl, false);
    io.AddKeyEvent(ImGuiKey_A, false);
    io.AddKeyEvent(ImGuiKey_Backspace, true);
    ImGui::NewFrame();
    CHECK(window.draw());
    ImGui::Render();
    CHECK(window.matches() == std::vector<std::string>{"b:working", "c:motor"});
    ImGui::DestroyContext(gui);
}
TEST_CASE("The library can scroll to a category below the first page") {
    auto* gui = ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.DisplaySize = {1160, 680};
    io.IniFilename = nullptr;
    io.Fonts->AddFontDefaultVector();
    unsigned char* atlas{};
    int width{}, height{};
    io.Fonts->GetTexDataAsRGBA32(&atlas, &width, &height);
    auto render = [&](LibraryWindow& window, bool press = false) {
        io.AddMousePosEvent(98, 148);
        io.AddMouseButtonEvent(0, press);
        ImGui::NewFrame();
        CHECK(window.draw());
        ImGui::Render();
    };
    LibraryWindow empty({});
    render(empty);
    CHECK(empty.matches().empty());
    grid::Library modules;
    for (int i = 10; i < 50; ++i) {
        const auto key = "test:module" + std::to_string(i);
        auto& module = modules[key];
        module.name = L"Module " + std::to_wstring(i);
        module.category = "test:group" + std::to_string(i);
        module.categoryName = L"Category " + std::to_wstring(i);
        module.slots = 1;
        module.buildings["plant"].part.name = module.name;
    }
    LibraryWindow window(std::move(modules));
    render(window);
    render(window);
    io.AddMouseWheelEvent(0, -8);
    render(window);
    render(window);
    render(window, true);
    render(window);
    REQUIRE(window.matches().size() == 1);
    CHECK(window.matches().front() > "test:module17");
    ImGui::DestroyContext(gui);
}
TEST_CASE("The library offers each connection type only where a spot accepts it") {
    for (unsigned type = 0; type < ports::typeCount; ++type) {
        CAPTURE(type);
        grid::Library modules;
        ports::Building building{};
        building.moduleSlots = 1;
        building.spots = {{"point", ports::only(type)}};
        add_connections(modules, "12/plant", building);
        REQUIRE(modules.size() == 1);
        CHECK(modules.contains(ports::types[type].id));
    }
}
TEST_CASE("The library groups compatible connections by family across buildings") {
    grid::Library modules;
    ports::Building building{};
    building.moduleSlots = 3;
    building.spots = {{"shared", ports::Access::shared}, {"out", ports::Access::mv}};
    add_connections(modules, "12/plant", building);
    REQUIRE(modules.size() == 2);
    const auto& mv = modules.at("mbf.test_mv").buildings.at("12/plant");
    CHECK(mv.limit == 2);
    CHECK(mv.capacity == 3);
    CHECK(mv.part.pixels.size() == 120);
    CHECK(modules.at("mbf.test_hv").buildings.at("12/plant").limit == 1);
    building.spots.push_back({"heat", ports::only(2)});
    add_connections(modules, "19/station", building);
    REQUIRE(modules.size() == 3);
    CHECK(modules.at("mbf.test_mv").buildings.size() == 2);
    CHECK(modules.at("mbf.test_mv").categoryName == L"Connections");
    CHECK(modules.at("mbf.test_mv").subgroup == L"Power connections");
    CHECK(modules.at("mbf.connection.heating_small").subgroup == L"Heating connections");
    modules["test:motor"] = {"test:motors", L"Motors", L"Motor", 1};
    LibraryWindow window(std::move(modules));
    window.filter(1);
    CHECK(window.matches() ==
          std::vector<std::string>{"mbf.connection.heating_small", "mbf.test_hv", "mbf.test_mv"});
    window.filter(2);
    CHECK(window.matches() == std::vector<std::string>{"test:motor"});
    window.filter(0);
    CHECK(window.matches().size() == 4);
    auto* gui = ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.DisplaySize = {960, 640};
    io.IniFilename = nullptr;
    ui::load_font();
    unsigned char* atlas{};
    int w{}, h{};
    io.Fonts->GetTexDataAsRGBA32(&atlas, &w, &h);
    for (bool press : {false, false, true, false}) {
        io.AddMousePosEvent(350, 136);
        io.AddMouseButtonEvent(0, press);
        ImGui::NewFrame();
        CHECK(window.draw());
        ImGui::Render();
    }
    REQUIRE(window.editing());
    io.AddInputCharactersUTF8("Power");
    ImGui::NewFrame();
    CHECK(window.draw());
    ImGui::Render();
    CHECK(window.matches() == std::vector<std::string>{"mbf.test_hv", "mbf.test_mv"});
    ImGui::DestroyContext(gui);
}
using BoundaryCall = void (*)();
using SaveCall = void (*)(Byte*);
BoundaryCall loadCall{}, importCall{}, releaseCall{}, afterImport{};
SaveCall saveCall{}, destroyCall{};
using ConstructCall = Byte* (*)(Byte*);
ConstructCall constructCall{};
int createdCount{}, destroyedCount{};
Byte* constructed(Byte* building) {
    ++createdCount;
    return building;
}
void destroyed(Byte*) {
    ++destroyedCount;
}
bool incompleteWrite{}, skipFolder{}, zipSave{}, expectUnmarked{};
fs::path slotPath;
int loadCount{}, releaseCount{}, saveCount{};
// Simulate the game's ZIP enumeration, packing and cleanup within the saved() call.
void* (*startPacking)(){};
fs::path zipTarget;
int enumerations{};
void* enumerate_zip() {
    ++enumerations;
    return &enumerations;
}
constexpr std::array zipBaseFiles{"header.bin", "buildings.bin", "buildings_game.bin", "vehicles.bin"};
void native_zip_files() {
    for (auto file : zipBaseFiles)
        std::ofstream(slotPath / file) << "native";
    if (!incompleteWrite)
        for (auto file : save::additionalFiles)
            std::ofstream(slotPath / file) << "extra";
}
void clean_zip_files() {
    for (auto file : zipBaseFiles)
        fs::remove(slotPath / file);
    for (auto file : save::additionalFiles)
        fs::remove(slotPath / file);
    fs::remove(slotPath / "ModularFramework.inventory");
    fs::remove(slotPath / "ModularFramework.snapshot");
}
void pack_zip() {
    native_zip_files();
    const auto previous = enumerations;
    REQUIRE(startPacking() == &enumerations);
    CHECK(enumerations == previous + 1);
    mz_zip_archive zip{};
    REQUIRE(mz_zip_writer_init_file(&zip, zipTarget.string().c_str(), 0));
    for (const auto& entry : fs::directory_iterator(slotPath)) {
        const auto data = save::read_file(entry.path());
        REQUIRE(mz_zip_writer_add_mem(&zip, entry.path().filename().string().c_str(), data.data(),
                                      data.size(), MZ_BEST_SPEED));
    }
    REQUIRE(mz_zip_writer_finalize_archive(&zip));
    REQUIRE(mz_zip_writer_end(&zip));
    clean_zip_files();
}
void saved(Byte* world) {
    // An autosave can set the ZIP flag inside the native call.
    world[0x14dee] = zipSave ? 1 : 0;
    if (!zipTarget.empty()) {
        pack_zip();
        return;
    }
    if (slotPath.filename() != "terrain_reload") {
        if (fs::exists(slotPath))
            CHECK(fs::exists(slotPath / "ModularFramework.saving") == !expectUnmarked);
        else
            REQUIRE(fs::create_directory(slotPath));
        if (skipFolder)
            return;
        if (!incompleteWrite)
            for (auto name : save::additionalFiles)
                std::ofstream(slotPath / name, std::ios::binary) << "extra";
    }
    for (auto name : {"header.bin", "buildings.bin", "buildings_game.bin", "vehicles.bin"})
        std::ofstream(slotPath / name, std::ios::binary) << "synthetic native save";
    ++saveCount;
}
void loaded() {
    if (!zipTarget.empty())
        clean_zip_files();
    ++loadCount;
}
// Custom Fields calls the import entry after it clears its field state.
int fieldLoads{};
void load_fields() {
    ++fieldLoads;
    importCall();
}
BoundaryCall menuImport{};
void initialized() {
    menuImport();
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
    else if (*original == reinterpret_cast<void*>(&constructed))
        constructCall = reinterpret_cast<ConstructCall>(replacement);
    else if (*original == reinterpret_cast<void*>(&destroyed))
        destroyCall = reinterpret_cast<SaveCall>(replacement);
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

TEST_CASE("The library and installer display profile text under Requirements") {
    grid::clear();
    grid::enable_installation(false);
    const MbfEquipment part{sizeof(MbfEquipment), "notes:pump", "notes:unit", 1};
    REQUIRE(equipment_service().registerEquipment(&part) == MBF_OK);
    const MbfBuildingGroup group{part.category, "Pumps", 1, 0, nullptr};
    const MbfBuildingProfile spec{sizeof(MbfBuildingProfile), 70, "notes_plant", 1, &group};
    const MbfGridPart option{part.id, "Pump", "Supplies water.", nullptr, 1};
    const grid::RequirementNotes notes[]{{L"Use the lower deck.", L"Keep the inlet clear."}};
    REQUIRE(grid::configure_package(&spec, &option, 1, nullptr, nullptr, 1, nullptr, nullptr, nullptr,
                                    notes) == MBF_OK);
    const auto view = grid::view({"notes_plant", 1, 1}, 70);
    REQUIRE(view);
    auto preview = *view;
    auto& cell = preview.groups.at(0).cells.at(0);
    REQUIRE_FALSE(open_installer(nullptr, preview, 0, true));
    auto& proposal = cell.choices.at(0);
    proposal.effectSummary = {L"Pump flow +2%", L"Power use -5%", L"Production 100% to 102%"};
    proposal.effects = {L"Author note", L"See module details"};
    REQUIRE(open_installer(nullptr, preview, 0));
    auto* gui = ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.DisplaySize = {1160, 680};
    io.IniFilename = nullptr;
    io.Fonts->AddFontDefaultVector();
    unsigned char* atlas{};
    int width{}, height{};
    io.Fonts->GetTexDataAsRGBA32(&atlas, &width, &height);
    // Capture the rendered text in memory. Never use the system clipboard.
    std::string rendered;
    io.UserData = &rendered;
    ImGui::GetPlatformIO().Platform_SetClipboardTextFn = [](ImGuiContext*, const char* text) {
        *static_cast<std::string*>(ImGui::GetIO().UserData) = text;
    };
    const auto check = [&](auto draw, bool removal = false) {
        rendered.clear();
        ImGui::NewFrame();
        ImGui::LogToClipboard();
        draw();
        ImGui::LogFinish();
        ImGui::Render();
        CHECK(rendered.find("Pump flow +2%") != std::string::npos);
        CHECK(rendered.find("Power use -5%") != std::string::npos);
        CHECK(rendered.find("Production 100% to 102%") != std::string::npos);
        CHECK(rendered.find("Author note") != std::string::npos);
        CHECK(rendered.find("See module details") == std::string::npos);
        if (removal) {
            CHECK(rendered.find("Remove this module?") != std::string::npos);
            return;
        }
        const auto first = rendered.find("Use the lower deck.");
        const auto last = rendered.find("Keep the inlet clear.");
        CHECK(rendered.find("Requirements") < first);
        CHECK(first < last);
        CHECK(last != std::string::npos);
    };
    check([] { draw_installer(); });
    close_installer();
    cell.installed = std::make_shared<grid::Part>(proposal);
    cell.keep = L"Another module";
    REQUIRE_FALSE(open_installer(nullptr, preview, 0, true));
    cell.keep.clear();
    REQUIRE(open_installer(nullptr, preview, 0, true));
    check([] { draw_installer(); }, true);
    close_installer();
    auto modules = grid::library();
    modules.at(part.id).buildings.begin()->second.part = proposal;
    grid::Library onlyPump;
    onlyPump.emplace(part.id, std::move(modules.at(part.id)));
    LibraryWindow library(std::move(onlyPump));
    check([&] { CHECK(library.draw()); });
    ImGui::DestroyContext(gui);
    grid::clear();
}

TEST_CASE("The installer remembers accepted choices by category and resets the quantity") {
    grid::clear();
    grid::enable_installation(false);
    const auto& api = equipment_service();
    const MbfEquipment parts[]{{sizeof(MbfEquipment), "multi:a", "multi:heat", 1},
                               {sizeof(MbfEquipment), "multi:b", "multi:heat", 1},
                               {sizeof(MbfEquipment), "multi:c", "multi:power", 1}};
    for (const auto& part : parts)
        REQUIRE(api.registerEquipment(&part) == MBF_OK);
    const MbfBuildingGroup groups[]{{"multi:heat", "Units", 4, 0, nullptr},
                                    {"multi:power", "Units", 2, 0, nullptr}};
    const MbfBuildingProfile spec{sizeof(MbfBuildingProfile), 70, "multi_plant", 2, groups};
    const MbfGridPart choices[]{{parts[0].id, "A", "A", nullptr, 4},
                                {parts[1].id, "B", "B", nullptr, 4},
                                {parts[2].id, "C", "C", nullptr, 2}};
    REQUIRE(mbfGrid(&api)->configure(&spec, choices, 3, nullptr) == MBF_OK);
    auto* gui = ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.DisplaySize = {960, 640};
    io.IniFilename = nullptr;
    io.Fonts->AddFontDefaultVector();
    unsigned char* atlas{};
    int width{}, height{};
    io.Fonts->GetTexDataAsRGBA32(&atlas, &width, &height);
    const auto click = [&](float x, float y) {
        for (bool down : {false, false, true, false}) {
            io.AddMousePosEvent(x, y);
            io.AddMouseButtonEvent(0, down);
            ImGui::NewFrame();
            draw_installer();
            ImGui::Render();
        }
    };
    const auto view = [](float x) { return grid::view({"multi_plant", x, 1}, 70, "plant"); };
    REQUIRE(open_installer(nullptr, *view(1), 3));
    click(100, 235); // B
    click(330, 584); // Max
    click(130, 584); // One fewer
    click(840, 584);
    REQUIRE_FALSE(installer_open());
    const auto first = view(1);
    for (auto index : {0, 1, 3}) {
        const auto& cell = first->groups[0].cells[index];
        REQUIRE(cell.installed);
        CHECK(cell.installed->id == "multi:b");
    }
    CHECK_FALSE(first->groups[0].cells[2].installed);
    REQUIRE(open_installer(nullptr, *first, 4));
    click(840, 584); // C in a different category with the same label
    REQUIRE_FALSE(installer_open());
    REQUIRE(open_installer(nullptr, *view(2), 0));
    click(100, 165); // A
    click(680, 584); // Cancel
    REQUIRE_FALSE(installer_open());
    REQUIRE(open_installer(nullptr, *view(2), 0));
    click(840, 584);
    REQUIRE_FALSE(installer_open());
    const auto second = view(2);
    REQUIRE(second->groups[0].cells[0].installed);
    CHECK(second->groups[0].cells[0].installed->id == "multi:b");
    CHECK_FALSE(second->groups[0].cells[1].installed);
    grid::set_recipe_reader([](const char*) { return std::string("workdays:1"); });
    grid::enable_installation(true);
    REQUIRE(open_installer(nullptr, *view(2), 2));
    click(270, 584); // Two copies
    click(840, 584);
    REQUIRE_FALSE(installer_open());
    const auto queued = view(2);
    REQUIRE(queued->queue.size() == 2);
    CHECK(queued->queue[0].slot == 2);
    CHECK(queued->queue[1].slot == 1);
    CHECK(queued->queue[1].module == "multi:b");
    REQUIRE(open_installer(nullptr, *queued, 3));
    click(100, 165);
    click(840, 584);
    REQUIRE_FALSE(installer_open());
    REQUIRE(open_installer(nullptr, *view(3), 0));
    click(840, 584);
    REQUIRE_FALSE(installer_open());
    REQUIRE(view(3)->queue.size() == 1);
    CHECK(view(3)->queue.front().module == "multi:a");
    ImGui::DestroyContext(gui);
    grid::enable_installation(false);
    grid::set_recipe_reader(nullptr);
    grid::clear();
}

TEST_CASE("Mock native calls draw cells, confirm removal, and recover the same saved slot") {
    static TsmHost host{};
    static std::array<Byte, 0xae9000> image{};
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
    redirect(base + 0x276c10, reinterpret_cast<void*>(&constructed));
    redirect(base + 0x17d500, reinterpret_cast<void*>(&destroyed));
    redirect(base + 0x2b08c0, reinterpret_cast<void*>(&released));
    redirect(base + 0x450f50, reinterpret_cast<void*>(&saved));
    redirect(base + 0x2a83e0, reinterpret_cast<void*>(&initialized));
    redirect(base + 0x455300, reinterpret_cast<void*>(&loaded));
    constexpr Byte zipCheck[]{0x80, 0xbf, 0xee, 0x4d, 0x01, 0x00, 0x00};
    for (auto rva : {0x450fdaU, 0x453198U})
        std::memcpy(base + rva, zipCheck, sizeof(zipCheck));
    // The test executable contains both the synthetic image and the existing call target.
    const auto call = [&](unsigned site, const Byte* target) {
        base[site] = 0xe8;
        put(base + site + 1, static_cast<int32_t>(reinterpret_cast<intptr_t>(target) -
                                                  reinterpret_cast<intptr_t>(base + site + 5)));
    };
    constexpr Byte flagRead[]{0x44, 0x0f, 0xb6, 0x05, 0x4e, 0x50, 0x73, 0x00};
    constexpr Byte nameRead[]{0x4c, 0x8d, 0x35, 0x02, 0x68, 0x73, 0x00};
    constexpr Byte beforePack[]{0x48, 0x89, 0x44, 0x24, 0x50};
    constexpr Byte afterPack[]{0x4c, 0x8b, 0xf0, 0x48, 0x85, 0xc0};
    std::memcpy(base + 0x2a8c21, flagRead, sizeof(flagRead));
    std::memcpy(base + 0x2a8497, nameRead, sizeof(nameRead));
    call(0x2a8ca6, base + 0x2a81d0);
    call(0x2b000b, base + 0x455300);
    REQUIRE(zip_load_binding(host));
    call(0x2b000b, base + 0x455301);
    CHECK_FALSE(zip_load_binding(host));
    call(0x2b000b, base + 0x455300);
    base[0x2b000b] = 0x90;
    CHECK_FALSE(zip_load_binding(host));
    call(0x2b000b, base + 0x455300);
    call(0x2a8ca6, base + 0x2a81d1);
    CHECK_FALSE(zip_load_binding(host));
    call(0x2a8ca6, base + 0x2a81d0);
    // Custom Fields redirects this call through an executable FF 25 relay.
    struct Relay {
        Byte* ptr{};
        ~Relay() {
            if (ptr)
                VirtualFree(ptr, 0, MEM_RELEASE);
        }
    } relay;
    SYSTEM_INFO system{};
    GetSystemInfo(&system);
    const auto origin = reinterpret_cast<uintptr_t>(base + 0x2b000b);
    const auto step = static_cast<uintptr_t>(system.dwAllocationGranularity);
    const auto aligned = origin - origin % step;
    for (uintptr_t offset = step; offset < 0x70000000 && !relay.ptr; offset += step) {
        for (const auto candidate : {aligned + offset, aligned > offset ? aligned - offset : 0}) {
            if (candidate)
                relay.ptr =
                    static_cast<Byte*>(VirtualAlloc(reinterpret_cast<void*>(candidate), step,
                                                    MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
            if (relay.ptr)
                break;
        }
    }
    REQUIRE(relay.ptr);
    call(0x2b000b, reinterpret_cast<const Byte*>(&load_fields));
    REQUIRE(zip_load_binding(host));
    redirect(relay.ptr, base + 0x455301);
    call(0x2b000b, relay.ptr);
    CHECK_FALSE(zip_load_binding(host));
    redirect(relay.ptr, reinterpret_cast<void*>(&load_fields));
    REQUIRE(zip_load_binding(host));
    relay.ptr[1] = 0x24;
    CHECK_FALSE(zip_load_binding(host));
    relay.ptr[1] = 0x25;
    REQUIRE(zip_load_binding(host));
    base[0x2a8c25] ^= 1;
    CHECK_FALSE(zip_load_binding(host));
    base[0x2a8c25] ^= 1;
    std::memcpy(base + 0x453274, beforePack, sizeof(beforePack));
    std::memcpy(base + 0x45327e, afterPack, sizeof(afterPack));
    call(0x453279, reinterpret_cast<const Byte*>(&enumerate_zip));
    host.allocNear = [](Byte* site, size_t) { return site + 0x1000; };
    std::array<Byte, 5> loadCallBefore{};
    std::memcpy(loadCallBefore.data(), base + 0x2b000b, loadCallBefore.size());
    start_inventory(host);
    CHECK(std::memcmp(loadCallBefore.data(), base + 0x2b000b, loadCallBefore.size()) == 0);
    CHECK(messages.find("ZIP import chain 2B000B") != std::string::npos);
    REQUIRE(zip_load_binding(host));
    // Invoke the typed callback without executing the synthetic relay.
    std::memcpy(&menuImport, relay.ptr + 6, sizeof(menuImport));
    REQUIRE(menuImport == &load_fields);
    std::memcpy(&startPacking, base + 0x453279 + 0x1000 + 6, sizeof(startPacking));
    REQUIRE(startPacking);
    REQUIRE(constructCall);
    REQUIRE(destroyCall);
    REQUIRE(saveCall);
    REQUIRE(loadCall);
    REQUIRE(importCall);
    REQUIRE(releaseCall);
    const auto& api = equipment_service();
    const MbfEquipment part{sizeof(MbfEquipment), "mock:boiler", "mock:heat", 1};
    const MbfEquipment extra{sizeof(MbfEquipment), "mock:boost", part.category, 1};
    register_definitions("mock.jsonc", R"({"version":1,"equipment":[
        {"id":"mock:boiler","category":"mock:heat","slots":1,"removalWaste":{"waste_steel":0.375}},
        {"id":"mock:boost","category":"mock:heat","slots":1,"removalWaste":{"waste_other":2}}
    ]})",
                         "mock");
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
        Controls controls{print, nullptr, nullptr, base};
        float top = 0;
        const bool firstUse = unmarked_session() != 0;
        const bool confirm = firstUse && state.confirmSession == unmarked_session();
        draw_grid(controls, context, window, {{model.get(), state}}, 0, top, 1);
        CHECK(top == (confirm                                          ? 112
                      : firstUse                                       ? 68
                      : model->blocked                                 ? 54
                      : shown(L"Change failed. Check the loader log.") ? 222
                                                                       : 196));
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
    // The library has no site or install button. Open, filter, resize and close it.
    REQUIRE(toggle_library(nullptr));
    render(0, 0, false);
    CHECK(ImGui::GetDrawData()->TotalVtxCount > 0);
    io.DisplaySize = {1160, 680};
    click(110, 200);
    click(330, 220);
    CHECK(installer_open());
    click(510, 96);
    CHECK(library_editing());
    REQUIRE(toggle_library(nullptr));
    CHECK_FALSE(installer_open());
    CHECK_FALSE(library_editing());
    REQUIRE(toggle_library(nullptr));
    render(0, 0, false);
    CHECK_FALSE(library_editing());
    // Pull the title bar to the left edge. Close follows the window.
    render(280, 45, false);
    render(280, 45, true);
    render(230, 45, true);
    render(230, 45, false);
    click(1094, 45);
    CHECK_FALSE(installer_open());
    CHECK_FALSE(grid::view(site, 70)->groups[0].cells[1].installed);
    io.DisplaySize = {960, 640};
    frame(205, 59);
    REQUIRE(installer_open());
    CHECK_FALSE(toggle_library(nullptr));
    REQUIRE(installer_open());
    frame(118, 40);
    CHECK(state.selected == -1);
    CHECK(shown(L"Boilers    1 of 2 slots free"));
    CHECK_FALSE(shown(L"Install a module"));
    render(0, 0, false);
    CHECK(ImGui::GetDrawData()->TotalVtxCount > 0);
    // No building draw calls between selecting a blocked entry and cancelling.
    click(100, 235);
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
    // The only available option is at the end of a long list.
    auto many = *grid::view(site, 70);
    auto& choices = many.groups[0].cells[1].choices;
    const auto available = choices.at(0);
    choices.assign(12, boost);
    choices.push_back(available);
    REQUIRE(open_installer(nullptr, many, 1));
    render(100, 300, false);
    render(100, 300, false);
    io.AddMouseWheelEvent(0, -12);
    render(100, 300, false);
    render(100, 300, false);
    click(100, 510);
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
    CHECK(removal_label(*model->groups[0].cells[0].installed) == L"Mixed waste  0.375 t");
    REQUIRE(model->groups[0].cells[1].installed->id == part.id);
    CHECK_FALSE(grid::change(*model, 0, {})); // Missing native binding.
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

    // Check both removal windows. Keep the module in place and let the player retry.
    put(world + 0x5e0, 2);
    grid::set_deposit(
        [](const grid::Site&, uint32_t, std::string_view, const grid::Part&) noexcept { return false; });
    frame(118, 40);
    frame(312, 119);
    frame(0, 0, false);
    CHECK(shown(L"Change failed. Check the loader log."));
    REQUIRE(grid::current(*model));
    REQUIRE(open_installer(nullptr, *model, 0, true));
    render(0, 0, false);
    click(840, 584);
    REQUIRE(installer_open());
    std::string rendered;
    io.UserData = &rendered;
    ImGui::GetPlatformIO().Platform_SetClipboardTextFn = [](ImGuiContext*, const char* text) {
        *static_cast<std::string*>(ImGui::GetIO().UserData) = text;
    };
    ImGui::NewFrame();
    ImGui::LogToClipboard();
    draw_installer();
    ImGui::LogFinish();
    ImGui::Render();
    CHECK(rendered.find("Removal unavailable. Check the building.") != std::string::npos);
    close_installer();
    REQUIRE(grid::current(*model));
    start_removal(host);
    put(world + 0x5e0, 0);
    frame(118, 66);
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
    static std::vector<std::string> notifications;
    notifications.clear();
    REQUIRE(events::api.base.subscribe(
                [](uint64_t, const char* slot) { notifications.emplace_back(slot); }) == MBF_OK);
    saveCall(world);
    REQUIRE(saveCount == 1);
    CHECK(notifications == std::vector<std::string>{name});
    CHECK_FALSE(ui::draw_inventory_notices(100));
    CHECK_FALSE(fs::exists(slotPath / "ModularFramework.saving"));
    REQUIRE(fs::exists(slotPath / "ModularFramework.inventory"));
    REQUIRE(fs::exists(slotPath / "ModularFramework.snapshot"));
    const auto& ids = events::api;
    MbfSaveSnapshot snapshot{sizeof(MbfSaveSnapshot)};
    REQUIRE(ids.snapshot(&snapshot) == MBF_OK);
    REQUIRE(snapshot.status == MBF_SAVE_VERIFIED);
    const std::string firstId(snapshot.id);
    REQUIRE(firstId.size() == 32);
    // The Windows folder name and the callback use different encodings.
    const auto originalPath = slotPath;
    slotPath = originalPath.parent_path() / (L"café_" + originalPath.filename().wstring());
    REQUIRE(fs::create_directory(slotPath));
    const auto accented = "save/" + slotPath.filename().string();
    std::memcpy(world + 0xa20, accented.c_str(), accented.size() + 1);
    saveCall(world);
    REQUIRE(save::read_inventory(slotPath, save::fingerprint(slotPath)));
    CHECK(notifications == std::vector<std::string>{name, "café_" + name});
    fs::remove_all(slotPath);
    slotPath = originalPath;
    std::memcpy(world + 0xa20, relative.c_str(), relative.size() + 1);
    uint64_t original{};
    REQUIRE(ids.buildingId(133, &original) == MBF_OK);
    REQUIRE(original);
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
    retry_inventory(GetTickCount64() + 31000);
    REQUIRE(grid::view(site, 70)->reason == grid::Block::timeout);
    CHECK(inventory_notice_pending(InventoryNotice::timeout));
    const auto expired = retry_session();
    REQUIRE(expired);
    request_inventory_retry(expired + 1);
    CHECK(retry_session() == expired);
    CHECK_THROWS(grid::capture({}));
    request_inventory_retry(expired);
    CHECK_FALSE(inventory_notice_pending(InventoryNotice::timeout));
    CHECK_FALSE(retry_session());
    REQUIRE(grid::view(site, 70)->reason == grid::Block::waiting);
    const auto now = GetTickCount64() + 200;
    retry_inventory(now);
    CHECK(grid::view(site, 70)->reason == grid::Block::waiting);
    CHECK(messages.find("inventory rejected") == std::string::npos);
    put(building, 133u);
    retry_inventory(now + 1);
    CHECK(grid::view(site, 70)->reason == grid::Block::waiting);
    retry_inventory(now + 101);
    REQUIRE(messages.find("inventory loaded") != std::string::npos);
    CHECK(inventory_notice_pending(InventoryNotice::retryOK));
    const auto revision = grid::view(site, 70)->revision;
    retry_inventory(now + 301);
    CHECK(grid::view(site, 70)->revision == revision);
    const auto restored = grid::view(site, 70);
    REQUIRE_FALSE(restored->blocked);
    CHECK_FALSE(restored->groups[0].cells[0].installed);
    CHECK(restored->groups[0].cells[1].installed);
    // No poll and no change of index, memory, asset, type, pose or construction progress.
    uint64_t same{};
    REQUIRE(ids.buildingId(133, &same) == MBF_OK);
    REQUIRE(same == original);
    Byte other{};
    destroyCall(&other);
    REQUIRE(ids.buildingId(133, &same) == MBF_OK);
    CHECK(same == original);
    destroyCall(building);
    uint32_t previousCounts[2]{};
    CHECK(mbfGrid(&api)->counts("mock_plant", 0, 0, previousCounts, 2) == MBF_STALE);
    REQUIRE(constructCall(building) == building);
    CHECK(createdCount == 1);
    CHECK(destroyedCount == 2);
    REQUIRE(ids.buildingId(133, &same) == MBF_OK);
    CHECK(same != original);
    // A constructor alone also retires a stale address.
    const auto second = same;
    REQUIRE(constructCall(building) == building);
    CHECK(messages.find("reused a tracked address") != std::string::npos);
    REQUIRE(ids.buildingId(133, &same) == MBF_OK);
    CHECK(same != second);
    const auto rebuilt = grid::view(site, 70, building_anchor(building, "mock_plant", 70));
    REQUIRE(rebuilt);
    CHECK(rebuilt->groups[0].cells[0].installed);
    CHECK_FALSE(rebuilt->groups[0].cells[1].installed);
    // An unchanged folder alone does not identify a ZIP save.
    const auto beforeZip = notifications.size();
    skipFolder = true;
    saveCall(world);
    CHECK(messages.find("No native folder change") != std::string::npos);
    CHECK(inventory_notice_pending(InventoryNotice::saveFailed));
    zipSave = true;
    saveCall(world);
    CHECK(messages.find("cannot verify ZIP save") != std::string::npos);
    CHECK(inventory_notice_pending(InventoryNotice::zip));
    CHECK(notifications.size() == beforeZip);
    CHECK_FALSE(fs::exists(slotPath / "ModularFramework.saving"));
    CHECK(save::read_inventory(slotPath, save::fingerprint(slotPath))->id == firstId);
    auto* notice = ImGui::CreateContext();
    auto& noticeIO = ImGui::GetIO();
    noticeIO.IniFilename = nullptr;
    noticeIO.DisplaySize = {800, 600};
    noticeIO.Fonts->AddFontDefaultVector();
    noticeIO.Fonts->Build();
    ImGui::NewFrame();
    CHECK(ui::draw_inventory_notices(200));
    CHECK_FALSE(noticeIO.WantCaptureMouse);
    CHECK_FALSE(noticeIO.WantCaptureKeyboard);
    ImGui::Render();
    CHECK(ImGui::GetDrawData()->TotalVtxCount > 0);
    // A warning stays until acknowledged. Only the button consumes a click.
    inventory_notice(InventoryNotice::subscriber);
    inventory_notice(InventoryNotice::subscriber);
    CHECK_FALSE(ui::acknowledge_inventory_notice(0, 0));
    const auto acknowledge = [] {
        for (int y = 0; y < 600; ++y)
            if (ui::acknowledge_inventory_notice(0.7F, static_cast<float>(y) / 600.F))
                return true;
        return false;
    };
    ImGui::NewFrame();
    CHECK(ui::draw_inventory_notices(15200));
    CHECK(inventory_notice_pending(InventoryNotice::zip));
    CHECK(acknowledge());
    CHECK_FALSE(inventory_notice_pending(InventoryNotice::zip));
    CHECK_FALSE(inventory_notice_pending(InventoryNotice::retryOK));
    CHECK(ui::draw_inventory_notices(99999));
    CHECK(acknowledge());
    CHECK_FALSE(inventory_notice_pending(InventoryNotice::subscriber));
    CHECK(inventory_notice_pending(InventoryNotice::saveFailed));
    CHECK_FALSE(acknowledge());
    ImGui::Render();
    inventory_notice(InventoryNotice::none);
    CHECK_FALSE(ui::draw_inventory_notices(100000));
    ImGui::DestroyContext(notice);
    saveCall(world);
    zipSave = false;
    world[0x14dee] = 0;
    skipFolder = false;
    CHECK_FALSE(fs::exists(slotPath / "ModularFramework.saving"));
    messages.clear();
    put(building, 0xffe8e8e8u);
    loadCall();
    CHECK_FALSE(ui::draw_inventory_notices(16000));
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
    CHECK(messages.find("match building instances") != std::string::npos);
    CHECK(inventory_notice_pending(InventoryNotice::building));
    REQUIRE(ids.snapshot(&snapshot) == MBF_OK);
    CHECK(snapshot.status == MBF_SAVE_REJECTED);
    CHECK(!snapshot.id[0]);
    messages.clear();
    put(building + 0x604, 1.F);
    list[133] = nullptr;
    list[134] = building;
    put(building, 134u);
    loadCall();
    REQUIRE_FALSE(grid::view(site, 70)->blocked);
    CHECK(grid::view(site, 70)->groups[0].cells[1].installed);
    uint64_t renumbered{};
    CHECK(ids.buildingId(133, &renumbered) == MBF_NOT_FOUND);
    REQUIRE(ids.buildingId(134, &renumbered) == MBF_OK);
    CHECK(renumbered == original);
    REQUIRE(ids.snapshot(&snapshot) == MBF_OK);
    CHECK(snapshot.status == MBF_SAVE_VERIFIED);
    CHECK(snapshot.id == firstId);
    uint32_t counts[2]{};
    REQUIRE(mbfGrid(&api)->counts("mock_plant", 0, 0, counts, 2) == MBF_OK);
    put(building + 0x604, 0.F);
    retry_inventory(now + 6000);
    put(building + 0x604, 1.F);
    CHECK(mbfGrid(&api)->counts("mock_plant", 0, 0, counts, 2) == MBF_STALE);
    // A changed pose is a different building, even at the same site.
    put(building + 0x320, 1.F);
    loadCall();
    CHECK(grid::view(site, 70)->reason == grid::Block::building);
    CHECK(ids.buildingId(134, &renumbered) == MBF_STALE);
    put(building + 0x320, 0.F);
    list[134] = nullptr;
    list[133] = building;
    put(building, 133u);
    loadCall();
    CHECK_FALSE(grid::view(site, 70)->blocked);
    CHECK(grid::view(site, 70)->groups[0].cells[1].installed);
    // Even when every byte repeats, the new native write must commit a different ID.
    for (const auto& entry : fs::directory_iterator(slotPath))
        fs::last_write_time(entry, fs::last_write_time(entry) - std::chrono::seconds(3));
    saveCall(world);
    REQUIRE(ids.snapshot(&snapshot) == MBF_OK);
    REQUIRE(snapshot.status == MBF_SAVE_VERIFIED);
    REQUIRE(snapshot.id != firstId);
    REQUIRE_FALSE(fs::exists(slotPath / "ModularFramework.saving"));
    loadCall();
    REQUIRE_FALSE(grid::view(site, 70)->blocked);
    CHECK(grid::view(site, 70)->groups[0].cells[1].installed);
    // Deletion can compact the list before the game rewrites the object index.
    const auto beforeMove = building_anchor(building, "mock_plant", 70);
    list[133] = nullptr;
    list[132] = building;
    retry_inventory(now + 8000);
    CHECK(building_anchor(building, "mock_plant", 70) == beforeMove);
    for (const auto& entry : fs::directory_iterator(slotPath))
        fs::last_write_time(entry, fs::last_write_time(entry) - std::chrono::seconds(3));
    saveCall(world);
    put(building, 132u);
    REQUIRE(ids.buildingId(132, &renumbered) == MBF_OK);
    CHECK(renumbered == original);
    CHECK(building_anchor(building, "mock_plant", 70) == beforeMove);
    const auto shifted = save::read_inventory(slotPath, save::fingerprint(slotPath));
    REQUIRE(shifted);
    CHECK(shifted->image.instances.find("mock_plant|70|132|") != std::string::npos);
    CHECK(shifted->image.equipment.find("mock_plant|70|132|") != std::string::npos);
    loadCall();
    REQUIRE_FALSE(grid::view(site, 70)->blocked);
    CHECK(grid::view(site, 70)->groups[0].cells[1].installed);
    list[132] = nullptr;
    list[133] = building;
    put(building, 133u);
    loadCall();
    REQUIRE_FALSE(grid::view(site, 70)->blocked);
    CHECK(grid::view(site, 70)->groups[0].cells[1].installed);
    // Two extra complete buildings at the same site cannot receive one another's inventory.
    Byte duplicateA[0x610]{}, duplicateB[0x610]{};
    std::memcpy(duplicateA, building, sizeof(duplicateA));
    std::memcpy(duplicateB, building, sizeof(duplicateB));
    put(duplicateA, 130u);
    put(duplicateB, 131u);
    put(duplicateA + 0x350, 10.F);
    put(duplicateB + 0x350, 10.F);
    list[130] = duplicateA;
    list[131] = duplicateB;
    loadCall();
    REQUIRE(grid::view(site, 70)->reason == grid::Block::recovery);
    CHECK(grid::view(site, 70)->groups[0].cells[1].installed);
    CHECK(grid::view({"mock_plant", 10, 0}, 70)->groups.empty());
    list[130] = nullptr;
    list[131] = nullptr;
    loadCall();
    REQUIRE(grid::usable());
    // A verified equipment section remains readable when a separate work or port check fails.
    const auto good = slotPath;
    slotPath = good.parent_path() / (name + "_recovery");
    fs::copy(good, slotPath, fs::copy_options::recursive);
    const auto recoverPath = relative + "_recovery";
    std::memcpy(world + 0xa20, recoverPath.c_str(), recoverPath.size() + 1);
    // A missing unrelated owner has no inventory. The other building remains editable.
    auto extended = shifted->image;
    extended.extensions["statistics"] = {1, std::string("x\0y", 3)};
    const auto headerEnd = extended.instances.find('\n');
    REQUIRE(headerEnd != std::string::npos);
    extended.instances =
        "MBFA1 ffff 2\n" + extended.instances.substr(headerEnd + 1) + "unrelated|72|22|0|0|0|0|0#ffff\n";
    (void)save::publish_inventory(slotPath, save::fingerprint(slotPath), save::encode_image(extended),
                                  [] { return true; });
    loadCall();
    REQUIRE(grid::usable());
    CHECK(grid::view(site, 70)->groups[0].cells[1].installed);
    saveCall(world);
    const auto resaved = save::read_inventory(slotPath, save::fingerprint(slotPath));
    REQUIRE(resaved);
    CHECK(resaved->image.extensions == extended.extensions);
    for (unsigned fault = 0; fault < 5; ++fault) {
        auto damagedImage = shifted->image;
        if (!fault)
            damagedImage.ports += "changed\n";
        else if (fault == 1)
            damagedImage.maintenance = "MBFM1 1\ninvalid\n";
        else if (fault == 2)
            damagedImage.connections = "MBFL1 1\ninvalid\n";
        else if (fault == 3) {
            damagedImage = extended;
            auto equipment = save::decode_equipment(damagedImage.equipment);
            equipment.emplace("unrelated|72|22|0|0|0|0|0#ffff", equipment.begin()->second);
            damagedImage.equipment = save::encode_equipment(equipment);
        } else
            damagedImage.orders = "MBFO1 1\ninvalid\n";
        const auto bad = save::encode_image(damagedImage);
        const auto retained =
            save::publish_inventory(slotPath, save::fingerprint(slotPath), bad, [] { return true; });
        loadCall();
        const auto recovered = grid::view(site, 70);
        REQUIRE(recovered->reason == grid::Block::recovery);
        CHECK(inventory_notice_pending(InventoryNotice::recovery));
        REQUIRE(recovered->groups.at(0).cells.at(1).installed);
        CHECK_FALSE(grid::change(*recovered, 1, {}));
        CHECK_THROWS(grid::capture({}));
        CHECK(ids.snapshot(&snapshot) == MBF_OK);
        CHECK(snapshot.status == MBF_SAVE_REJECTED);
        CHECK(save::read_inventory(slotPath, save::fingerprint(slotPath))->id == retained);
    }
    fs::remove_all(slotPath);
    slotPath = good;
    std::memcpy(world + 0xa20, relative.c_str(), relative.size() + 1);
    loadCall();
    REQUIRE(grid::usable());
    // The game creates a new slot. An incomplete save must not look like first use.
    slotPath = good.parent_path() / (name + "_new");
    const auto fresh = relative + "_new";
    std::memcpy(world + 0xa20, fresh.c_str(), fresh.size() + 1);
    incompleteWrite = true;
    saveCall(world);
    incompleteWrite = false;
    CHECK(fs::exists(slotPath / "ModularFramework.saving"));
    CHECK_THROWS(save::has_inventory_files(slotPath));
    fs::remove_all(slotPath);
    // Simulate a return after the original four files and before the tail files.
    slotPath = good.parent_path() / (name + "_partial");
    fs::copy(good, slotPath, fs::copy_options::recursive);
    const auto partial = relative + "_partial";
    std::memcpy(world + 0xa20, partial.c_str(), partial.size() + 1);
    incompleteWrite = true;
    saveCall(world);
    incompleteWrite = false;
    REQUIRE(fs::exists(slotPath / "ModularFramework.saving"));
    const auto recoveryRoot = good.parent_path().parent_path() / "ModularFrameworkRecovery";
    CHECK_FALSE(fs::exists(recoveryRoot / slotPath.filename()));
    const auto interrupted = save::read_file(slotPath / "ModularFramework.saving");
    loadCall();
    CHECK(grid::view(site, 70)->reason == grid::Block::interrupted);
    CHECK(inventory_notice_pending(InventoryNotice::interrupted));
    CHECK_FALSE(unmarked_session());
    // A rejected source cannot authorize replacing the interrupted destination.
    saveCall(world);
    CHECK(save::read_file(slotPath / "ModularFramework.saving") == interrupted);
    CHECK_THROWS(save::read_inventory(slotPath, save::fingerprint(slotPath)));
    const auto damagedSlot = slotPath;
    slotPath = good;
    std::memcpy(world + 0xa20, relative.c_str(), relative.size() + 1);
    loadCall();
    REQUIRE(grid::usable());
    slotPath = damagedSlot;
    std::memcpy(world + 0xa20, partial.c_str(), partial.size() + 1);
    save::write_new(slotPath / "ModularFramework.inventory.tmp", "partial inventory");
    save::write_new(slotPath / "ModularFramework.snapshot.tmp", "partial snapshot");
    // No change, ZIP and another incomplete native write must leave the evidence intact.
    skipFolder = true;
    saveCall(world);
    zipSave = true;
    saveCall(world);
    zipSave = false;
    skipFolder = false;
    incompleteWrite = true;
    saveCall(world);
    incompleteWrite = false;
    CHECK(save::read_file(slotPath / "ModularFramework.saving") == interrupted);
    CHECK(save::read_file(slotPath / "ModularFramework.snapshot.tmp") == "partial snapshot");
    CHECK_FALSE(inventory_notice_pending(InventoryNotice::interruptedReplaced));
    const auto noticesBeforeOverwrite = notifications.size();
    // Two quick mock writes can have the same timestamp. The full write must
    // change all four native timestamps to confirm the overwrite.
    for (auto nativeFile : {"header.bin", "buildings.bin", "buildings_game.bin", "vehicles.bin"}) {
        const auto file = slotPath / nativeFile;
        fs::last_write_time(file, fs::last_write_time(file) - std::chrono::seconds(3));
    }
    saveCall(world);
    REQUIRE(inventory_notice_pending(InventoryNotice::interruptedReplaced));
    CHECK_FALSE(inventory_notice_pending(InventoryNotice::saveFailed));
    CHECK(notifications.size() == noticesBeforeOverwrite + 1);
    CHECK_FALSE(fs::exists(slotPath / "ModularFramework.saving"));
    CHECK_FALSE(fs::exists(slotPath / "ModularFramework.inventory.tmp"));
    CHECK_FALSE(fs::exists(slotPath / "ModularFramework.snapshot.tmp"));
    const auto overwritten = save::read_inventory(slotPath, save::fingerprint(slotPath));
    REQUIRE(overwritten);
    CHECK(overwritten->id != shifted->id);
    CHECK_FALSE(fs::exists(recoveryRoot / slotPath.filename()));
    loadCall();
    REQUIRE(grid::usable());
    CHECK(grid::view(site, 70)->groups[0].cells[1].installed);
    fs::remove_all(slotPath);
    slotPath = good;
    std::memcpy(world + 0xa20, relative.c_str(), relative.size() + 1);
    const auto originalInventory = save::read_file(slotPath / "ModularFramework.inventory");
    auto unsupported = save::decode(originalInventory);
    unsupported.version = 2;
    const auto numbered =
        "autosave" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    // The slot name controls only the success notice. Log and notify subscribers in every case.
    const auto overwriteTest = [&](const std::string& slotName, save::SaveIssue issue) {
        inventory_notice(InventoryNotice::none);
        messages.clear();
        slotPath = good.parent_path() / slotName;
        REQUIRE_FALSE(fs::exists(slotPath));
        REQUIRE_FALSE(fs::exists(recoveryRoot / slotName));
        fs::copy(good, slotPath, fs::copy_options::recursive);
        const auto dest = "save/" + slotName;
        std::memcpy(world + 0xa20, dest.c_str(), dest.size() + 1);
        std::ofstream(slotPath / "ModularFramework.inventory", std::ios::binary)
            << (issue == save::SaveIssue::damaged ? "corrupt" : save::encode(unsupported));
        if (issue == save::SaveIssue::interrupted)
            save::write_new(slotPath / "ModularFramework.saving", "stale");
        if (slotName == numbered && issue == save::SaveIssue::incompatible) {
            skipFolder = true;
            saveCall(world);
            skipFolder = false;
            REQUIRE(inventory_notice_pending(InventoryNotice::saveFailed));
        }
        const auto subscribers = notifications.size();
        saveCall(world);
        REQUIRE(save::read_inventory(slotPath, save::fingerprint(slotPath)));
        CHECK(notifications.size() == subscribers + 1);
        CHECK_FALSE(inventory_notice_pending(InventoryNotice::saveFailed));
        CHECK_FALSE(inventory_notice_pending(InventoryNotice::saveOK));
        CHECK(inventory_notice_pending(InventoryNotice::incompatibleReplaced) ==
              (issue == save::SaveIssue::incompatible && slotName != numbered));
        CHECK(inventory_notice_pending(InventoryNotice::interruptedReplaced) ==
              (issue == save::SaveIssue::interrupted));
        CHECK(inventory_notice_pending(InventoryNotice::damagedReplaced) ==
              (issue == save::SaveIssue::damaged));
        if (issue == save::SaveIssue::incompatible)
            CHECK(messages.find("replaced incompatible destination") != std::string::npos);
        CHECK_FALSE(fs::exists(recoveryRoot / slotName));
        fs::remove_all(slotPath);
    };
    overwriteTest(numbered, save::SaveIssue::incompatible);
    overwriteTest(numbered + "_manual", save::SaveIssue::incompatible);
    overwriteTest(numbered, save::SaveIssue::interrupted);
    overwriteTest(numbered, save::SaveIssue::damaged);
    slotPath = good;
    std::memcpy(world + 0xa20, relative.c_str(), relative.size() + 1);
    std::ofstream(slotPath / "ModularFramework.inventory", std::ios::binary) << save::encode(unsupported);
    loadCall();
    CHECK(inventory_notice_pending(InventoryNotice::format));
    CHECK_FALSE(inventory_notice_pending(InventoryNotice::file));
    std::ofstream(slotPath / "ModularFramework.inventory", std::ios::binary) << originalInventory;
    std::ofstream(slotPath / "header.bin") << "different";
    loadCall();
    CHECK(grid::view(site, 70)->reason == grid::Block::snapshot);
    CHECK(inventory_notice_pending(InventoryNotice::snapshot));
    frame(0, 0, false);
    CHECK(shown(L"Inventory does not match this save."));
    const auto oldSession = rejected_session();
    REQUIRE(oldSession);
    loadCall();
    reset_rejected(oldSession);
    CHECK_FALSE(grid::usable());
    const auto dialog = ImGui::CreateContext();
    auto& dialogIO = ImGui::GetIO();
    dialogIO.IniFilename = nullptr;
    dialogIO.DisplaySize = {800, 600};
    dialogIO.Fonts->AddFontDefaultVector();
    dialogIO.Fonts->Build();
    auto clickNotice = [](float x) {
        ImGui::NewFrame();
        REQUIRE(ui::draw_inventory_notices(GetTickCount64()));
        ImGui::Render();
        for (int y = 0; y < 600; ++y)
            if (ui::acknowledge_inventory_notice(x, static_cast<float>(y) / 600.F))
                return;
        FAIL("Missing recovery button");
    };
    clickNotice(.7F); // Dismiss
    CHECK_FALSE(inventory_notice_pending(InventoryNotice::snapshot));
    CHECK_FALSE(grid::usable());
    show_recovery(rejected_session());
    clickNotice(.25F); // Ask
    clickNotice(.25F); // Cancel
    CHECK_FALSE(grid::usable());
    clickNotice(.25F);
    clickNotice(.7F);
    REQUIRE(grid::usable());
    CHECK(save::read_file(slotPath / "ModularFramework.inventory") == originalInventory);
    saveCall(world);
    REQUIRE(save::read_inventory(slotPath, save::fingerprint(slotPath)));
    loadCall();
    REQUIRE(grid::usable());
    std::ofstream(slotPath / "ModularFramework.inventory") << "damaged";
    loadCall();
    REQUIRE(rejected_session());
    std::ofstream(slotPath / "ModularFramework.inventory") << "changed";
    reset_rejected(rejected_session());
    CHECK_FALSE(grid::usable());
    CHECK_THROWS(grid::capture({}));
    std::ofstream(slotPath / "ModularFramework.inventory") << "invalid";
    loadCall();
    CHECK(grid::view(site, 70)->reason == grid::Block::file);
    fs::remove(slotPath / "ModularFramework.inventory");
    loadCall();
    CHECK(grid::view(site, 70)->reason == grid::Block::file);
    CHECK_FALSE(unmarked_session());
    CHECK_THROWS(grid::capture({}));
    fs::remove(slotPath / "ModularFramework.snapshot");
    loadCall();
    REQUIRE(ids.snapshot(&snapshot) == MBF_OK);
    CHECK(snapshot.status == MBF_SAVE_UNMARKED);
    CHECK(inventory_notice_pending(InventoryNotice::firstUse));
    REQUIRE(grid::view(site, 70)->blocked);
    expectUnmarked = true;
    saveCall(world);
    expectUnmarked = false;
    CHECK_FALSE(inventory_notice_pending(InventoryNotice::saveFailed));
    CHECK_FALSE(save::has_inventory_files(slotPath));
    clickNotice(.25F);
    clickNotice(.7F);
    REQUIRE(grid::usable());
    CHECK_FALSE(save::has_inventory_files(slotPath));
    ImGui::DestroyContext(dialog);
    loadCall();
    const auto previous = unmarked_session();
    REQUIRE(previous);
    loadCall();
    initialize_unmarked(previous);
    REQUIRE(grid::view(site, 70)->blocked);
    std::ofstream(slotPath / "ModularFramework.snapshot") << "appeared";
    initialize_unmarked(unmarked_session());
    REQUIRE(grid::view(site, 70)->blocked);
    CHECK_FALSE(unmarked_session());
    fs::remove(slotPath / "ModularFramework.snapshot");
    CHECK(inventory_notice_pending(InventoryNotice::file));
    loadCall();
    frame(90, 39);
    CHECK(shown(L"First use in this republic"));
    REQUIRE(grid::view(site, 70)->blocked);
    frame(480, 39);
    CHECK(shown(L"Cancel"));
    CHECK(shown(L"Previous modules, wear and orders will be unavailable."));
    REQUIRE(grid::view(site, 70)->blocked);
    frame(90, 39);
    frame(370, 39);
    REQUIRE_FALSE(grid::view(site, 70)->blocked);
    REQUIRE(ids.snapshot(&snapshot) == MBF_OK);
    CHECK(snapshot.status == MBF_SAVE_NEW);
    CHECK(inventory_notice_pending(InventoryNotice::firstOK));
    REQUIRE(ids.buildingId(133, &original) == MBF_OK);
    put(building + 0x604, 0.F);
    retry_inventory(now + 10000);
    put(building + 0x604, 1.F);
    REQUIRE(ids.buildingId(133, &renumbered) == MBF_OK);
    CHECK(renumbered != original);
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
    zipSave = true;
    saveCall(world);
    zipSave = false;
    world[0x14dee] = 0;
    CHECK(inventory_notice_pending(InventoryNotice::firstOK));
    CHECK_FALSE(inventory_notice_pending(InventoryNotice::zip));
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
    // A real ZIP inside the native save. No writes or callbacks for the matching folder.
    save::write_new(saveFolder / "ModularFramework.inventory", originalInventory);
    const auto notified = notifications.size();
    nativePath(relative);
    zipTarget = saveFolder;
    zipTarget += ".zip";
    clean_zip_files();
    zipSave = true;
    world[0x14dee] = 1;
    saveCall(world);
    REQUIRE_FALSE(inventory_notice_pending(InventoryNotice::zip));
    CHECK(inventory_notice_pending(InventoryNotice::zipSubscriber));
    REQUIRE(ids.snapshot(&snapshot) == MBF_OK);
    REQUIRE(snapshot.status == MBF_SAVE_VERIFIED);
    const std::string firstZipId(snapshot.id);
    // The autosave sets its flag inside the native call. Overwrite with a different layout.
    REQUIRE(grid::change(*grid::view(site, 70), 0, {}));
    world[0x14dee] = 0;
    save::write_new(slotPath / "ModularFramework.inventory", "old menu extraction");
    save::write_new(slotPath / "ModularFramework.snapshot.tmp", "interrupted");
    saveCall(world);
    REQUIRE_FALSE(inventory_notice_pending(InventoryNotice::zip));
    REQUIRE(ids.snapshot(&snapshot) == MBF_OK);
    const std::string zipId(snapshot.id);
    CHECK(firstZipId != zipId);
    CHECK(save::read_file(saveFolder / "ModularFramework.inventory") == originalInventory);
    CHECK_FALSE(fs::exists(saveFolder / "ModularFramework.saving"));
    CHECK(notifications.size() == notified);
    // The native import deletes its files. The verified image must survive that deletion.
    base[zipLoadFlag] = 1;
    std::memcpy(base + zipLoadName, relative.c_str(), relative.size() + 1);
    nativePath("terrain_reload");
    native_zip_files();
    releaseCall();
    const auto previousFields = fieldLoads;
    const auto previousLoads = loadCount;
    reload();
    CHECK(fieldLoads == previousFields + 1);
    CHECK(loadCount == previousLoads + 1);
    REQUIRE(grid::usable());
    CHECK_FALSE(grid::view(site, 70)->groups[0].cells[0].installed);
    REQUIRE(ids.snapshot(&snapshot) == MBF_OK);
    CHECK(snapshot.status == MBF_SAVE_VERIFIED);
    CHECK(zipId == snapshot.id);
    CHECK_FALSE(fs::exists(slotPath / "header.bin"));
    // An incomplete save cannot retain the previous pair or emit a success.
    nativePath(relative);
    incompleteWrite = true;
    save::write_new(slotPath / "ModularFramework.inventory", "old");
    save::write_new(slotPath / "ModularFramework.snapshot", "old");
    saveCall(world);
    CHECK(inventory_notice_pending(InventoryNotice::zip));
    incompleteWrite = false;
    nativePath("terrain_reload");
    native_zip_files();
    reload();
    CHECK_FALSE(grid::usable());
    CHECK(inventory_notice_pending(InventoryNotice::zipLoad));
    CHECK(ids.snapshot(&snapshot) == MBF_OK);
    CHECK(snapshot.status == MBF_SAVE_REJECTED);
    CHECK(notifications.size() == notified);
    fs::remove(zipTarget);
    zipTarget.clear();
    zipSave = false;
    world[0x14dee] = base[zipLoadFlag] = 0;
    grid::clear();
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
    CHECK_FALSE(fs::exists(recoveryRoot / name));
    for (const auto* extraFile : save::additionalFiles)
        fs::remove(slotPath / extraFile);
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
        const Controls controls{overlayPrint, nullptr, nullptr, base, nullptr, ordered};
        float height = 0;
        draw_grid(controls, overlayContext, overlayWindow, {{&model, state}}, 0, height, 1);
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

    // Two four-slot groups share room for the tooltip and the popup.
    {
        grid::View turbines{}, transformers{};
        transformers.connection = true;
        turbines.groups.push_back({L"Turbines", std::vector<grid::Cell>(4)});
        transformers.groups.push_back({L"Transformers", std::vector<grid::Cell>(4)});
        for (unsigned i = 0; i < 4; ++i) {
            turbines.groups.front().cells[i].index = i;
            transformers.groups.front().cells[i].index = i;
        }
        transformers.spotStatus = {L"1 HV free", L"4 MV free"};
        WindowState turbineState, transformerState;
        const Controls controls{overlayPrint, nullptr, nullptr, base};
        auto combined = [&](float scale, float mouseY, bool click = false, float mouseX = 66) {
            texts.clear();
            mx = mouseX * scale;
            my = 12 + mouseY * scale;
            base[0xa9ef51] = click;
            float y = 12;
            draw_grid(controls, overlayContext, overlayWindow,
                      {{&turbines, turbineState}, {&transformers, transformerState}}, 0, y, scale);
            return (y - 12) / scale;
        };
        for (const float scale : {0.5F, 1.F, 1.5F}) {
            CHECK(combined(scale, 0) == 256);
            CHECK(labelled(L"Transformers    4 of 4 slots free").at(0).second == 12 + 98 * scale);
            CHECK(labelled(L"Spots    4 MV free").at(0).second == 12 + 230 * scale);
        }
        auto part = std::make_shared<grid::Part>();
        part->name = L"Turbine";
        part->details = L"Small turbine";
        turbines.groups.front().cells.front().installed = part;
        turbines.groups.front().cells.front().serial = 1;
        CHECK(combined(1, 59) == 256);
        CHECK(labelled(L"Small turbine").size() == 1);
        CHECK(labelled(L"Transformers    4 of 4 slots free").empty());
        CHECK(combined(1, 59, true) == 256);
        CHECK(turbineState.selected == 0);
        CHECK(combined(1, 157) == 256);
        CHECK(labelled(L"Cancel").size() == 1);
        CHECK(labelled(L"Transformers    4 of 4 slots free").empty());
        auto transformer = std::make_shared<grid::Part>();
        transformer->name = L"HV transformer";
        auto& connection = transformers.groups.front().cells.front();
        connection.installed = transformer;
        connection.serial = 1;
        CHECK(combined(1, 138, true, 118) == 256);
        CHECK(transformerState.selected == -1);
        turbineState = {};
        CHECK(combined(1, 138, true, 118) == 256);
        CHECK(transformerState.selected == 0);
        CHECK(turbineState.selected == -1);
        transformerState = {};
        turbines.groups.front().cells.emplace_back().index = 4;
        CHECK(combined(1, 0) == 328);
        CHECK(labelled(L"Transformers    3 of 4 slots free").at(0).second == 182);
        transformers.queue = turbines.queue = view()->queue;
        transformers.queue.front().slot = -1;
        CHECK(combined(1, 0) == 354);
        CHECK(labelled(L"1 waiting.").size() == 1);
    }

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
    // An order keeps its cancel control when the provider hides the slot.
    {
        static uint32_t capacity = 4;
        const MbfBuildingGroup units{"over:unit", "Units", 4, 0, nullptr};
        const MbfBuildingProfile dynamic{sizeof(MbfBuildingProfile), 7, "overlay_dynamic", 1, &units};
        REQUIRE(grid::configure_package(&dynamic, options, 1, nullptr, nullptr, 1,
                                        [](const char*, float, float) { return capacity; }) == MBF_OK);
        const grid::Site yard{dynamic.asset, 3, 3};
        const auto current = [&] { return grid::view(yard, 7, "yard"); };
        for (auto remaining : {2U, 0U}) {
            capacity = 4;
            REQUIRE(grid::change(*current(), 3, single.id));
            REQUIRE(connections::add({yard, "yard", 0, grid::InstallPhase::queued, 0, 7, "mbf.test_mv",
                                      connections::default_cost(0), "line"}));
            capacity = remaining;
            REQUIRE(current()->groups.at(0).cells.size() == remaining);
            REQUIRE(current()->queue.size() == 2);
            CHECK(connections::installations().empty());
            frame(0, *current(), overlayBuilding, false);
            const auto row = labelled(L"Queued 1    Small    Slot 4 unavailable");
            REQUIRE(row.size() == 1);
            at = row.front().second + 8;
            frame(538, *current());
            CHECK(state.cancel == current()->queue.front().generation);
            CHECK_FALSE(state.cancelConnection);
            press(L"Cancel order", *current());
            REQUIRE(current()->queue.size() == 1);
            CHECK(current()->queue.front().connection);
            REQUIRE(connections::installations().size() == 1);
            // A connection without a usable spot has its own cancel control.
            auto power = *current();
            power.connection = true;
            power.groups.clear();
            frame(0, power, overlayBuilding, false);
            const auto line = labelled(L"Queued 1    MV transformer    Slot unavailable");
            REQUIRE(line.size() == 1);
            at = line.front().second + 8;
            frame(538, power);
            CHECK(state.cancelConnection);
            press(L"Cancel order", power);
            CHECK(current()->queue.empty());
        }
    }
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
