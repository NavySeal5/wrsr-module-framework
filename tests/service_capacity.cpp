#include "native_people_hooks.hpp"
#include "native_status.hpp"
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <limits>
#include <tesmio_api.h>
#include <vector>
namespace mbf::native::service_capacity {
bool install(const TsmHost&) noexcept;
}
namespace {
using Byte = unsigned char;
using Kind = mbf::native::people::Kind;
constexpr Byte utilization[]{0x8B, 0x82, 0x1C, 0x0A, 0,    0,    0x0F, 0xAF,
                             0xC1, 0x66, 0x0F, 0x6E, 0xC0, 0x0F, 0x5B, 0xC0};
constexpr Byte score[]{0x41, 0x8B, 0x80, 0x1C, 0x0A, 0, 0, 0xF3, 0x0F, 0x5C, 0xC8, 0x41, 0x0F, 0xAF, 0xC2};
constexpr Byte supply[]{0x4D, 0x63, 0x90, 0x24, 0x0A, 0, 0, 0x48, 0xC1, 0xF9, 3, 0x49, 0x0F, 0xAF, 0xCA};
constexpr Byte caption[]{0x49, 0x8B, 0x7E, 8, 0x49, 0x2B, 0x3E, 0x48, 0xC1, 0xFF, 3, 0x8B,
                         0xB0, 0x24, 0x0A, 0, 0,    0x0F, 0xAF, 0xB0, 0x1C, 0x0A, 0, 0};
std::array<void*, 4> hooks{};
unsigned count{};
unsigned reads{};
std::shared_ptr<const mbf::SiteEffects> current{}, later{};
std::shared_ptr<const mbf::SiteEffects> make_snapshot(int jobs, int experts, int places) {
    mbf::SiteEffects effects;
    REQUIRE(effects.catalog.add({sizeof(MbfEquipment), "demo:part", "demo:group", 1}));
    effects.active = {{"demo:part", 1}};
    effects.modifiers = {
        {"demo", "demo:workers", "demo:part", "mbf:worker_slots", "mbf:flat", static_cast<double>(jobs) - 10},
        {"demo", "demo:experts", "demo:part", "mbf:educated_worker_slots", "mbf:flat",
         static_cast<double>(experts) - 3},
        {"demo", "demo:places", "demo:part", "mbf:service_slots", "mbf:flat",
         static_cast<double>(places) - 4}};
    return std::move(effects).freeze();
}
int bind(void*, void* hook, void**, const Byte*, size_t, const char*) {
    hooks.at(count++) = hook;
    return 1;
}
void quiet(const char*, ...) {}
template <class T> void put(std::vector<Byte>& destination, size_t offset, T value) {
    std::memcpy(destination.data() + offset, &value, sizeof value);
}
} // namespace
namespace mbf::native {
std::shared_ptr<const SiteEffects> site_effects(const void*, queries::Mask, Identity*) noexcept {
    ++reads;
    return reads == 1 ? current : later;
}
} // namespace mbf::native
int mbf::native::people::staff_design(const Identity&, Kind kind) noexcept {
    using namespace mbf::native;
    if (status(Route::workforce) != Availability::ready)
        return 0;
    return kind == Kind::worker ? 10 : 3;
}
extern "C" std::uint64_t mbf_service_pair(const void*, int, int) noexcept;
extern "C" float mbf_test_service(void**, void*, unsigned);
TEST_CASE("Effective service limits retain actual prison occupancy and current capacity") {
    using namespace mbf::native;
    using service_capacity::install;
    TsmHost host{};
    host.log = quiet;
    host.installInlineHook = bind;
    std::vector<Byte> image(0xae9000), building(0x1000), definition(0xb00);
    host.exeBase = image.data();
    host.exeSize = 0xae9000;
    const auto set = [&](size_t address, std::span<const Byte> expected) {
        std::memcpy(image.data() + address, expected.data(), expected.size());
    };
    set(0x37552E, utilization);
    set(0x8712B1, score);
    set(0x871271, supply);
    set(0x770E9F, caption);
    image[0x770E9F] ^= 1;
    CHECK_FALSE(install(host));
    CHECK(count == 0);
    image[0x770E9F] ^= 1;
    REQUIRE(install(host));
    REQUIRE(count == 4);
    put(building, 0x318, definition.data());
    put(building, 0x8, 64);
    put(building, 0xDDC, 21.F);
    put(building, 0xDEC, 10);
    put(building, 0xDF0, 3);
    put(definition, 0xA1C, 10);
    put(definition, 0xA24, 4);
    const auto saved = building, design = definition;
    const auto step = [&](unsigned index) { return mbf_test_service(hooks.data(), building.data(), index); };
    report(Route::services, true);
    report(Route::workforce, true);
    current = make_snapshot(15, 5, 6);
    later = make_snapshot(5, 2, 1);
    const auto pair = [&]() { return mbf_service_pair(building.data(), 4, 10); };
    CHECK(pair() == ((15ull << 32) | 6ull));
    CHECK(reads == 1);
    CHECK(pair() == ((5ull << 32) | 1ull));
    CHECK(reads == 2);
    reads = 0;
    CHECK(step(0) == 90.F);
    CHECK(reads == 1);
    later = current;
    CHECK(step(0) == 90.F);
    CHECK(step(2) == 22.F / 90.F);
    CHECK(step(3) == 8090.F);
    // The test design has 10 workers, 3 specialists and 4 places per specialist.
    for (const int type : {4, 0x1b, 0x19}) {
        put(definition, 0x368, type);
        later = make_snapshot(10, 3, 4);
        CHECK(step(0) == 40.F);
        later = make_snapshot(20, 3, 4);
        CHECK(step(0) == 12.F);
        later = make_snapshot(10, 6, 4);
        CHECK(step(0) == 12.F);
        later = make_snapshot(20, 6, 4);
        CHECK(step(0) == 24.F);
        later = make_snapshot(15, 6, 4);
        CHECK(step(0) == 18.F);
    }
    put(definition, 0x368, 0);
    later = make_snapshot(5, 2, 1);
    CHECK(step(0) == 5.F);
    CHECK(step(2) == -3.F / 5.F);
    CHECK(step(3) == 8005.F);
    later = make_snapshot(20, 3, std::numeric_limits<int>::max());
    CHECK(step(0) == 40.F);
    CHECK(step(2) == 12.F / 40.F);
    CHECK(step(3) == 8040.F);
    for (int ratio : {0, -1}) {
        CHECK(mbf_service_pair(building.data(), ratio, 10) == ((10ull << 32) | static_cast<unsigned>(ratio)));
    }
    later = current;
    report(Route::workforce, false);
    CHECK(step(0) == 60.F);
    report(Route::services, false);
    reads = 0;
    CHECK(step(0) == 40.F);
    CHECK(pair() == ((10ull << 32) | 4ull));
    CHECK(reads == 0);
    report(Route::workforce, true);
    CHECK(step(0) == 40.F);
    CHECK(reads == 0);
    report(Route::services, true);
    current.reset();
    later.reset();
    CHECK(step(0) == 40.F);
    CHECK(building == saved);
    CHECK(definition == design);
}
