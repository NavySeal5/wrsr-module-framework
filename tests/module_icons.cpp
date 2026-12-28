#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "module_icons.hpp"
#include "native_canvas.hpp"
#include "overlay_panel.hpp"
#include <catch2/catch_test_macros.hpp>
#include <d3d11.h>
#include <fstream>
#include <vanilla_ui_extender_api.h>
#include <wrl/client.h>
namespace {
using namespace mbf;
using namespace mbf::native;
using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;
// 2 x 1 RGBA. The first pixel has half opacity. The second pixel is clear.
constexpr unsigned char png[] = {
    137, 80, 78, 71, 13, 10,  26, 10,  0,   0,   0,   13, 73, 72, 68, 82, 0,  0,  0,  2,  0,   0,   0,   1,
    8,   6,  0,  0,  0,  244, 34, 127, 138, 0,   0,   0,  15, 73, 68, 65, 84, 24, 87, 99, 248, 207, 200, 212,
    192, 0,  4,  0,  10, 148, 1,  131, 15,  147, 185, 35, 0,  0,  0,  0,  73, 69, 78, 68, 174, 66,  96,  130};
constexpr unsigned char invisible[] = {
    137, 80, 78, 71, 13, 10,  26, 10,  0,   0,   0,  13, 73, 72, 68, 82, 0,  0,  0,  2,   0,   0,   0,   1,
    8,   6,  0,  0,  0,  244, 34, 127, 138, 0,   0,  0,  14, 73, 68, 65, 84, 24, 87, 99,  248, 207, 200, 196,
    0,   2,  0,  8,  20, 1,   3,  165, 240, 119, 97, 0,  0,  0,  0,  73, 69, 78, 68, 174, 66,  96,  130};
void put(const fs::path& path, std::span<const unsigned char> bytes = png) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    REQUIRE(out.good());
}
std::vector<std::string> paths;
int register_texture(const char* path) {
    paths.emplace_back(path);
    return paths.back().ends_with("mv.png") ? 0 : static_cast<int>(paths.size());
}
int drawn{};
icons::Bounds area{};
unsigned tint{};
void image(const TsmCanvas*, int handle, float x, float y, float w, float h, unsigned color) {
    drawn = handle;
    area = {x, y, w, h};
    tint = color;
}
TEST_CASE("Workshop PNGs override module pixels in both renderers") {
    const fs::path root = fs::path(MBF_FIXTURE_ROOT) / "module-icon-test";
    const std::array roots{root / "steam", root / "wip"};
    const auto item = roots[0] / "2/media_soviet/gui/mbf";
    const auto local = roots[1] / "test/media_soviet/gui/mbf";
    put(item / "connections/hv.png");
    put(item / "connections/mv.png");
    put(item / "connections/unused.png");
    put(item / "modules/heating/boiler.standard_coal.png");
    put(item / "modules/heating/empty.png", invisible);
    put(item / "modules/heating/invalid.png", std::span(png).first(16));
    put(item / "modules/heating/bad id.png");
    put(item / "modules/heating/other.png", {});
    put(roots[0] / "10/media_soviet/gui/mbf/connections/hv.png", invisible);
    put(local / "connections/hv.png", invisible);
    put(local / "connections/steam_output.png");
    // Match the native resolver. An unreadable first match must not select different art in the overlay.
    put(local / "modules/heating/other.png");
    paths.clear();
    const auto pointer = root / "cursor.png";
    put(pointer);
    icons::load(roots, register_texture, nullptr, pointer);
    REQUIRE(paths == std::vector<std::string>{"gui/mbf/connections/hv.png", "gui/mbf/connections/mv.png",
                                              "gui/mbf/modules/heating/boiler.standard_coal.png",
                                              "gui/mbf/connections/steam_output.png"});
    TsmCanvas canvas{};
    canvas.structSize = sizeof(canvas);
    canvas.image = image;
    icons::Bounds box{0, 0, 60, 50};
    CHECK_FALSE(icons::draw(nullptr, "mbf.test_hv", box));
    CHECK_FALSE(icons::draw(&canvas, "mbf.test_mv", box));
    CHECK_FALSE(icons::draw(&canvas, "heating:empty", box));
    CHECK_FALSE(icons::draw(&canvas, "heating:missing", box));
    CHECK(icons::draw(&canvas, "mbf.test_hv", box));
    CHECK(drawn == 1);
    CHECK(icons::draw(&canvas, "mbf.connection.steam_output", box));
    CHECK(drawn == 4);
    canvas.structSize = offsetof(TsmCanvas, image);
    CHECK_FALSE(icons::draw(&canvas, "mbf.test_hv", box));
    canvas.structSize = sizeof(canvas);
    const auto part = grid::unassigned_part("heating:boiler.standard_coal");
    REQUIRE(part.pixels.size() == 120);
    REQUIRE(icons::draw(&canvas, part.id, box));
    Controls ui{};
    ui.canvas = &canvas;
    const Canvas gridCanvas{ui, nullptr, nullptr, 1, false};
    drawn = 0;
    gridCanvas.icon(10, 20, part, 5);
    CHECK(drawn == 3);
    CHECK(tint == 0xffffffff);
    CHECK(area.x == 10);
    CHECK(area.y == 30);
    CHECK(area.width == 60);
    CHECK(area.height == 30);
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    REQUIRE(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0,
                                        D3D11_SDK_VERSION, &device, nullptr, &context)));
    CHECK_FALSE(icons::view(part.id, box));
    icons::upload(device.Get());
    auto* gui = ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.DisplaySize = {960, 640};
    io.IniFilename = nullptr;
    unsigned char* atlas{};
    int width{}, height{};
    io.Fonts->GetTexDataAsRGBA32(&atlas, &width, &height);
    const auto cursorFrame = [&](bool covered, bool hidden) {
        io.AddMousePosEvent(100, 100);
        ImGui::NewFrame();
        ui::draw_pointer(covered, hidden);
        ImGui::Render();
        CHECK_FALSE(io.MouseDrawCursor);
        return ImGui::GetDrawData()->TotalVtxCount;
    };
    CHECK(cursorFrame(true, true) == 4);
    CHECK(cursorFrame(false, true) == 0);
    CHECK(cursorFrame(true, false) == 0);
    ImGui::DestroyContext(gui);
    CHECK_FALSE(icons::view("heating:empty", box));
    CHECK_FALSE(icons::view("heating:other", box));
    CHECK(icons::view("mbf.test_mv", box));
    auto* view = icons::view(part.id, box);
    REQUIRE(view);
    CHECK(box.y == 10);
    CHECK(box.height == 30);
    ComPtr<ID3D11Resource> resource;
    view->GetResource(&resource);
    ComPtr<ID3D11Texture2D> texture, readback;
    REQUIRE(SUCCEEDED(resource.As(&texture)));
    D3D11_TEXTURE2D_DESC desc{};
    texture->GetDesc(&desc);
    CHECK(desc.Width == 2);
    CHECK(desc.Height == 1);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &readback)));
    context->CopyResource(readback.Get(), texture.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    REQUIRE(SUCCEEDED(context->Map(readback.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
    const auto* rgba = static_cast<unsigned char*>(mapped.pData);
    CHECK(rgba[0] == 255);
    CHECK(rgba[1] == 1);
    CHECK(rgba[2] == 2);
    CHECK(rgba[3] == 128);
    CHECK(rgba[7] == 0);
    context->Unmap(readback.Get(), 0);
    icons::upload(nullptr);
    CHECK_FALSE(icons::view(part.id, box));
    icons::upload(device.Get());
    CHECK(icons::view(part.id, box));
    icons::load(roots, nullptr, nullptr);
    CHECK_FALSE(icons::draw(&canvas, part.id, box));
    icons::upload(device.Get());
    CHECK(icons::view(part.id, box));
    icons::upload(nullptr);
}
} // namespace
