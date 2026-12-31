#include "equipment.hpp"
#include "grid.hpp"
#include "package_loader.hpp"
#include "providers.hpp"
#include "selectors.hpp"
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdarg>
#include <cstdio>
#include <string>
#include <tesmio_api.h>
#include <vector>

extern "C" int TsmPluginInit(const TsmHost*, TsmPluginInfo*) noexcept;
extern "C" int TsmPluginStart() noexcept;
namespace {
std::vector<std::string> messages;
void receive(const char* format, ...) {
    char text[512]{};
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    messages.emplace_back(text);
}
bool reported(std::string_view expected) {
    return std::ranges::any_of(messages, [&](const auto& text) { return text.find(expected) != text.npos; });
}
const void* service(const char* id, unsigned version) {
    const std::string_view name(id);
    if (name == MBF_SERVICE_NAME && version == MBF_API_VERSION)
        return &mbf::equipment_service();
    if (name == MBF_SELECTOR_SERVICE && version == MBF_SELECTOR_VERSION)
        return &mbf::selector_service();
    if (name == MBF_PROVIDERS_SERVICE_NAME && version == MBF_PROVIDERS_VERSION)
        return &mbf::providers::service();
    return nullptr;
}
TEST_CASE("The example provider restores both named bindings on an unopened site") {
    using namespace mbf;
    static TsmHost host{};
    host.apiVersion = TSM_API_VERSION;
    host.structSize = sizeof(host);
    host.log = receive;
    host.consume = service;
    TsmPluginInfo info{};
    REQUIRE(TsmPluginInit(&host, &info) == 0);
    REQUIRE(TsmPluginStart() == 0);
    PackageLoader loader;
    const std::array roots{std::filesystem::path(MBF_PROVIDER_FIXTURES)};
    REQUIRE(loader.prepare(roots, {}).accepted == 2);
    REQUIRE(loader.commit()->accepted.size() == 2);
    const grid::Site site{"900/plant", 10, 12};
    const grid::Anchors sites{{site, "counter:1"}};
    grid::enable_installation(false);
    const auto view = grid::view(site, 6, "counter:1");
    REQUIRE(view);
    REQUIRE(grid::change(*view, 0, "meterkit:gauge"));
    grid::update_providers(3);
    CHECK(reported("meter:rating 120.00"));
    grid::update_providers(3);
    grid::update_providers(4.5);
    const auto image = grid::capture(sites);
    grid::clear();
    CHECK(reported("released meter:rating"));
    messages.clear();
    REQUIRE(grid::restore(image, sites) == 0);
    grid::update_providers(4.5);
    CHECK(reported("elapsed restored 1.500 days"));
    CHECK(reported("double restored 3.000 days"));
    grid::clear();
}
} // namespace