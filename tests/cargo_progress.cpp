#include "cargo_progress.hpp"
#include "native_status.hpp"
#include "native_storage_hooks.hpp"
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <tesmio_api.h>
#include <vector>

namespace {
using Byte = unsigned char;
std::array<void*, 27> hooks{};
unsigned count{};
unsigned calls{}, direction{};
const void* active{};
uintptr_t slot{}, carrier{};
float multiplier{};
} // namespace
namespace mbf::native {
std::shared_ptr<const SiteEffects> transfer_effects(const void* station, unsigned, float) noexcept {
    static const auto effects = std::make_shared<SiteEffects>();
    return station == active ? effects : nullptr;
}
float apply_transfer(const SiteEffects&, uintptr_t row, unsigned route, float step, uintptr_t vehicle,
                     uintptr_t) noexcept {
    ++calls;
    direction = route;
    slot = row;
    carrier = vehicle;
    return step * multiplier;
}
} // namespace mbf::native
extern "C" float mbf_test_progress(void*, void*, void*, unsigned, unsigned, float);
TEST_CASE("Station factors pass through native power interpolation on all cargo paths") {
    using namespace mbf::native;
    using namespace mbf::native::cargo_progress;
    constexpr Route groups[]{Route::load,       Route::unload,       Route::water_load, Route::water_unload,
                             Route::waste_load, Route::waste_unload, Route::objects};
    std::vector<Byte> image(0xae9000), object(0x1840);
    TsmHost host{};
    host.exeBase = image.data();
    host.exeSize = 0xae9000;
    host.installInlineHook = [](void*, void* hook, void**, const Byte*, size_t, const char*) {
        hooks.at(count++) = hook;
        return 1;
    };
    for (const auto& path : paths)
        for (auto read : {path.initial, path.powered})
            std::memcpy(image.data() + read.rva, read.bytes.data(), read.bytes.size());
    constexpr Byte cabin[]{0x44, 0x0F, 0x28, 0xC0, 0xF3, 0x45, 0x0F, 0x59,
                           0xC6, 0x48, 0x8B, 0x8D, 0xD0, 0x03, 0x00, 0x00};
    CHECK_FALSE(install_cabins(host));
    for (unsigned group = 0; group < 7; ++group) {
        const auto last = group == 6 ? 12 : group;
        image[paths[last].powered.rva] ^= 1;
        CHECK_FALSE(install_factors(host, group));
        REQUIRE(count == 2 * group);
        image[paths[last].powered.rva] ^= 1;
        REQUIRE(install_factors(host, group));
        report(groups[group], true);
        CHECK_FALSE(install_factors(host, group));
    }
    REQUIRE(count == 26);
    std::memcpy(image.data() + 0x6c7f32, cabin, sizeof(cabin));
    REQUIRE(install_cabins(host));
    REQUIRE(count == 27);
    report(Route::cabins, true);
    std::array<Byte, 32> rows{};
    const Byte* range[]{rows.data(), rows.data() + rows.size()};
    std::memcpy(object.data() + 0x3b8, range, sizeof(range));
    const auto* def = object.data();
    std::memcpy(object.data() + 0x1748, &def, sizeof(def));
    constexpr unsigned routes[]{0, 1, 2, 3, 4, 5, 6, 6, 6, 6, 7, 7, 7};
    for (unsigned i = 0; i < 13; ++i) {
        CAPTURE(i);
        const auto check = [&](unsigned phase, float power) {
            calls = 0;
            const auto value =
                mbf_test_progress(hooks.at(i * 2 + phase), object.data(), range, i, phase, power);
            CHECK(calls == (active ? 1u : 0u));
            if (!active)
                return value;
            CHECK(direction == routes[i]);
            CHECK(slot == (i < 2 ? reinterpret_cast<uintptr_t>(rows.data() + 16) : 0));
            CHECK(carrier == reinterpret_cast<uintptr_t>(object.data()));
            return value;
        };
        const float factors[]{2, 4};
        std::memcpy(object.data() + 0xa34, factors, sizeof(factors));
        const auto before = object;
        const float base = factors[routes[i] & 1];
        active = range;
        multiplier = 1.5F;
        CHECK(check(0, 0) == base * multiplier);
        CHECK(check(1, 0) == 1);
        CHECK(check(1, .5F) == 1 + (base * multiplier - 1) * .5F);
        CHECK(check(1, 1) == base * multiplier);
        multiplier = .125F;
        CHECK(check(0, 0) == (i < 2 ? 1 : -1) * base * multiplier);
        active = nullptr;
        CHECK(check(0, 0) == base);
        CHECK(check(1, .5F) == 1 + (base - 1) * .5F);
        CHECK(object == before);
        const float unity = 1;
        std::memcpy(object.data() + 0xa34 + 4 * (routes[i] & 1), &unity, sizeof(float));
        active = range;
        multiplier = 1.5F;
        CHECK(check(0, 0) == 1.5F);
        CHECK(check(1, .5F) == 1.25F);
        std::memcpy(object.data() + 0xa34, factors, sizeof(factors));
        const auto group = groups[i < 6 ? i : 6];
        report(group, false);
        calls = 0;
        CHECK(mbf_test_progress(hooks.at(i * 2), object.data(), range, i, 0, 0) == base);
        CHECK(mbf_test_progress(hooks.at(i * 2 + 1), object.data(), range, i, 1, .5F) ==
              1 + (base - 1) * .5F);
        CHECK(calls == 0);
        report(group, true);
    }
    active = range;
    multiplier = 2;
    const unsigned cabinType = 7;
    std::memcpy(object.data() + 0x2b8, &cabinType, sizeof(cabinType));
    CHECK(mbf_test_progress(hooks[0], object.data(), range, 0, 0, 0) == 2);
    CHECK(mbf_test_progress(hooks[2], object.data(), range, 1, 0, 0) == 4);
    CHECK(mbf_test_progress(hooks[10], object.data(), range, 5, 0, 0) == 4);
    CHECK(mbf_test_progress(hooks[26], object.data(), range, 13, 0, 6) == 12);
    CHECK(direction == 0);
    CHECK(slot == reinterpret_cast<uintptr_t>(rows.data() + 16));
    std::memset(object.data() + 0x1748, 0, sizeof(def));
    calls = 0;
    CHECK(mbf_test_progress(hooks[0], object.data(), range, 0, 0, 0) == 2);
    CHECK(mbf_test_progress(hooks[2], object.data(), range, 1, 0, 0) == 4);
    CHECK(mbf_test_progress(hooks[10], object.data(), range, 5, 0, 0) == 4);
    CHECK(calls == 0);
    std::memcpy(object.data() + 0x1748, &def, sizeof(def));
    std::memset(object.data() + 0x2b8, 0, sizeof(cabinType));
    range[1] = rows.data() + 16;
    CHECK(mbf_test_progress(hooks[26], object.data(), range, 13, 0, 6) == 6);
    CHECK(mbf_test_progress(hooks[0], object.data(), range, 0, 0, 0) == 2);
}
