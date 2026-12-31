#include "native_people_hooks.hpp"
#include "native_status.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <limits>
#include <tesmio_api.h>
#include <vector>

extern "C" int mbf_test_people(void*, void*, unsigned);

namespace {
using namespace mbf;
using namespace mbf::native;
using namespace mbf::native::people;
using Byte = unsigned char;
TEST_CASE("Staff captions use the caller and verify the site counts") {
    CHECK(caption_role(0x778783, true, true) == Kind::worker);
    CHECK(caption_role(0x778920, true, true) == Kind::educated);
    CHECK_FALSE(caption_role(0x778920, true, false));
    CHECK_FALSE(caption_role(0x778783, false, true));
    CHECK_FALSE(caption_role(0, true, true));
    CHECK_FALSE(caption_role(0, false, false));
    CHECK(caption_role(0, false, true) == Kind::educated);
}
TEST_CASE("Both roles must contribute in the original proportion to increase service") {
    CHECK(mixed_places(13, 13, 13, 13, 12) == 156);
    CHECK(mixed_places(16, 13, 13, 13, 12) == 156);
    CHECK(mixed_places(13, 16, 13, 13, 12) == 156);
    CHECK(mixed_places(16, 16, 13, 13, 12) == 192);
    CHECK(mixed_places(16, 14, 13, 13, 12) == 168);
    CHECK(mixed_places(12, 16, 13, 13, 12) == 144);
    CHECK(mixed_places(16, 0, 13, 13, 12) == 0);
    CHECK(mixed_places(0, 16, 13, 13, 12) == 0);
    CHECK(mixed_places(12, 15, 10, 15, 12) == 180);
    CHECK(mixed_places(10, 18, 10, 15, 12) == 180);
    CHECK(mixed_places(12, 18, 10, 15, 12) == 216);
}
TEST_CASE("People limits scale the saved staff fraction and protect divisors and products") {
    SiteEffects effects{};
    REQUIRE(effects.catalog.add({sizeof(MbfEquipment), "demo:part", "demo:group", 1}));
    effects.active = {{"demo:part", 1}};
    const auto effect = [&](std::string id, double value) {
        effects.modifiers = {{"demo", "demo:change", "demo:part", id, "mbf:additive", value}};
    };
    effect("mbf:worker_slots", .5);
    CHECK(limit(effects, Kind::worker, 8, 8, 0) == 12);
    CHECK(limit(effects, Kind::worker, 6, 8, 0) == 9);
    CHECK(limit(effects, Kind::worker, 5, 8, 0) == 7);
    CHECK(limit(effects, Kind::worker, 9, 8, 0) == 9);
    CHECK(limit(effects, Kind::worker, 50000, 100000, 0) == 75000);
    CHECK(limit(effects, Kind::worker, 0, 8, 0) == 0);
    CHECK(limit(effects, Kind::educated, 6, 6, 0) == 6);
    effect("mbf:educated_worker_slots", .25);
    CHECK(limit(effects, Kind::educated, 13, 13, 0) == 16);
    CHECK(limit(effects, Kind::educated, 7, 13, 0) == 8);
    CHECK(limit(effects, Kind::worker, 13, 13, 0) == 13);
    effect("mbf:educated_worker_slots", -.5);
    CHECK(limit(effects, Kind::educated, 7, 8, 0) == 4);
    CHECK(limit(effects, Kind::educated, 3, 8, 0) == 3);
    effect("mbf:resident_capacity", .25);
    CHECK(limit(effects, Kind::residence, 24, 0, 0) == 30);
    effect("mbf:passenger_capacity", .5);
    CHECK(limit(effects, Kind::passenger, 24, 0, 0) == 36);
    CHECK(limit(effects, Kind::residence, 24, 0, 0) == 24);
    effect("mbf:service_slots", .5);
    CHECK(limit(effects, Kind::service, 3, 0, 5) == 4);
    CHECK(limit(effects, Kind::service, 3, 0, std::numeric_limits<int>::max()) == 3);
    effect("mbf:service_slots", -1);
    CHECK(limit(effects, Kind::service, 3, 0, 5) == 3);
    effect("mbf:living_quality", .25);
    CHECK(quality(effects, .5f) == .625f);
    effects.active.clear();
    CHECK(quality(effects, .5f) == .5f);
}
constexpr Byte sim[]{0xf3, 0x0f, 0x10, 0x82, 0xb4, 0x0e, 0, 0, 0xf2, 0x0f, 0x10, 0x1d, 0x8a, 0x93, 0x0d, 0};
constexpr Byte display[]{0xf3, 0x0f, 0x10, 0x86, 0xb4, 0x0e, 0, 0, 0x48, 0x8d, 0x0d, 0xa9, 0xea, 0x23, 0};
constexpr Byte home[]{0x49, 0x8b, 0x82, 0x70, 9, 0, 0, 0xf3, 0x0f, 0x2c, 0x88, 0x8c, 0, 0, 0};
constexpr Byte service[]{0x8b, 0x88, 0x24, 0x0a, 0,    0,    0x0f, 0xaf, 0x8f,
                         0xec, 0x0d, 0,    0,    0x66, 0x0f, 0x6e, 0xc1};
constexpr Byte workers[]{0x44, 0x8b, 0xa3, 0xec, 0x0d, 0,    0, 0x44, 0x2b,
                         0xe0, 0x44, 0x2b, 0xa3, 0x44, 0x0c, 0, 0};
constexpr Byte educated[]{0x44, 0x8b, 0xbb, 0xf0, 0x0d, 0,    0, 0x44, 0x2b,
                          0xf8, 0x44, 0x2b, 0xbb, 0x5c, 0x0c, 0, 0};
constexpr Byte ratio[]{0x66, 0x0f, 0x6e, 0x83, 0xec, 0x0d, 0, 0, 0x0f, 0x5b, 0xc0, 0xf3, 0x0f, 0x5e, 0xf0};

constexpr Byte stationA[]{0x48, 0x8B, 0x80, 0xA8, 3, 0, 0, 0xF3, 0x44, 0x0F, 0x2C, 0xA0, 0x8C, 0, 0, 0};
constexpr Byte stationB[]{0x48, 0x8B, 0x80, 0xA8, 3, 0, 0, 0xF3, 0x44, 0x0F, 0x2C, 0xB8, 0x8C, 0, 0, 0};
constexpr Byte stationC[]{0x48, 0x8B, 0x80, 0xA8, 3, 0, 0, 0xF3, 0x0F, 0x2C, 0x88, 0x8C, 0, 0, 0};
constexpr Byte serviceR14[]{0x49, 0x8B, 0x86, 0x18, 0x03, 0x00, 0x00, 0x66,
                            0x0F, 0x6E, 0xA8, 0x24, 0x0A, 0x00, 0x00};
constexpr Byte serviceRsi[]{0x48, 0x8B, 0x86, 0x18, 0x03, 0x00, 0x00, 0x66,
                            0x0F, 0x6E, 0xA8, 0x24, 0x0A, 0x00, 0x00};
constexpr Byte serviceRbx[]{0x48, 0x8B, 0x83, 0x18, 0x03, 0x00, 0x00, 0x66,
                            0x0F, 0x6E, 0xA8, 0x24, 0x0A, 0x00, 0x00};
constexpr Byte serviceRbx0[]{0x48, 0x8B, 0x83, 0x18, 0x03, 0x00, 0x00, 0x66,
                             0x0F, 0x6E, 0x80, 0x24, 0x0A, 0x00, 0x00};
constexpr Byte serviceRdi[]{0x48, 0x8B, 0xBB, 0x18, 0x03, 0x00, 0x00, 0x66,
                            0x0F, 0x6E, 0xAF, 0x24, 0x0A, 0x00, 0x00};
constexpr Byte serviceWater[]{0x66, 0x0F, 0x6E, 0xAF, 0x24, 0x0A, 0x00, 0x00,
                              0xF3, 0x0F, 0x10, 0x97, 0xC0, 0x09, 0x00, 0x00};
constexpr Byte serviceSchoolA[]{0x66, 0x0F, 0x6E, 0x80, 0x24, 0x0A, 0x00, 0x00,
                                0xF3, 0x44, 0x0F, 0x5E, 0xE1, 0x0F, 0x5B, 0xC0};
constexpr Byte serviceSchoolB[]{0x66, 0x0F, 0x6E, 0x80, 0x24, 0x0A, 0x00, 0x00,
                                0xF3, 0x0F, 0x5E, 0xD1, 0x0F, 0x5B, 0xC0};
constexpr Byte serviceSchoolC[]{0x66, 0x0F, 0x6E, 0x80, 0x24, 0x0A, 0x00, 0x00,
                                0xF3, 0x44, 0x0F, 0x5E, 0xD1, 0x0F, 0x5B, 0xC0};
constexpr Byte home8769cb[]{0x49, 0x8B, 0x80, 0x70, 0x09, 0x00, 0x00, 0x66, 0x0F, 0x6E, 0xCA,
                            0x0F, 0x5B, 0xC9, 0xF3, 0x0F, 0x10, 0x80, 0x8C, 0x00, 0x00, 0x00};
constexpr Byte home876a24[]{0x49, 0x8B, 0x86, 0x70, 0x09, 0x00, 0x00, 0x66, 0x0F, 0x6E, 0xCD,
                            0x0F, 0x5B, 0xC9, 0xF3, 0x0F, 0x10, 0x80, 0x8C, 0x00, 0x00, 0x00};
constexpr Byte home876b8e[]{0x48, 0x8B, 0x82, 0x70, 0x09, 0x00, 0x00, 0x66, 0x41, 0x0F, 0x6E, 0xC8,
                            0x0F, 0x5B, 0xC9, 0xF3, 0x0F, 0x10, 0x80, 0x8C, 0x00, 0x00, 0x00};
constexpr Byte home876d03[]{0x49, 0x8B, 0x80, 0x70, 0x09, 0x00, 0x00, 0x66, 0x41, 0x0F, 0x6E, 0xD9,
                            0x0F, 0x5B, 0xDB, 0xF3, 0x0F, 0x10, 0x88, 0x8C, 0x00, 0x00, 0x00};
constexpr Byte home876e13[]{0x48, 0x8B, 0x82, 0x70, 0x09, 0x00, 0x00, 0x66, 0x0F, 0x6E,
                            0xD9, 0xF3, 0x0F, 0x10, 0x88, 0x8C, 0x00, 0x00, 0x00};
constexpr Byte home877037[]{0x49, 0x8B, 0x83, 0x70, 0x09, 0x00, 0x00, 0x66, 0x0F, 0x6E, 0xD3,
                            0x0F, 0x5B, 0xD2, 0xF3, 0x0F, 0x10, 0x88, 0x8C, 0x00, 0x00, 0x00};
constexpr Byte home7a0e64[]{0x48, 0x8B, 0x86, 0x70, 0x09, 0x00, 0x00, 0xF3,
                            0x0F, 0x2C, 0x88, 0x8C, 0x00, 0x00, 0x00};
constexpr Byte staffLabel[]{0x89, 0x6C, 0x24, 0x48, 0x41, 0x0F, 0x28, 0xD2, 0x48, 0x89, 0x44,
                            0x24, 0x40, 0x48, 0x8B, 0xD7, 0x44, 0x89, 0x74, 0x24, 0x38};
constexpr Byte teacherLabel[]{0x89, 0x5C, 0x24, 0x48, 0x48, 0x89, 0x44, 0x24, 0x40,
                              0x89, 0x74, 0x24, 0x38, 0x8B, 0x44, 0x24, 0x68};
std::array<void*, 34> hooks{};
std::array<Byte*, 34> entries{};
unsigned installed{};
void quiet(const char*, ...) {}
int bind(void* entry, void* hook, void**, const Byte*, size_t, const char*) {
    const auto found = std::find(entries.begin(), entries.end(), entry);
    if (found == entries.end())
        return 0;
    const auto index = static_cast<size_t>(found - entries.begin());
    hooks.at(index) = hook;
    ++installed;
    // Simulate a loader failure on the staff caption after three vacancy reads.
    return index != 32;
}
template <class T> void put(std::vector<Byte>& data, size_t offset, T value) {
    std::memcpy(data.data() + offset, &value, sizeof value);
}
TEST_CASE("People hooks reject changed bytes and preserve all original reads after partial setup") {
    std::vector<Byte> image(0xae9000);
    TsmHost host{};
    host.structSize = sizeof(host);
    host.exeBase = image.data();
    host.exeSize = 0xae9000;
    host.log = quiet;
    host.installInlineHook = bind;
    size_t next{};
    const auto at = [&](size_t rva, std::span<const Byte> data) {
        entries.at(next++) = image.data() + rva;
        std::memcpy(image.data() + rva, data.data(), data.size());
    };
    at(0x878406, sim);
    at(0x7a2508, display);
    at(0x8718c1, home);
    at(0x871ea1, home);
    at(0x19f06d, service);
    at(0x86752a, workers);
    at(0x8670c0, educated);
    at(0x867655, ratio);
    at(0x867da9, stationA);
    at(0x869099, stationA);
    at(0x86abea, stationB);
    at(0x86db1e, stationC);
    at(0x18abd4, serviceR14);
    at(0x1982f7, serviceRsi);
    at(0x19918a, serviceR14);
    at(0x199a2f, serviceRsi);
    at(0x19d7ed, serviceRbx);
    at(0x19e59d, serviceRbx);
    at(0x1eda05, serviceR14);
    at(0x19cc8f, serviceRdi);
    at(0x19c4ef, serviceWater);
    at(0x18b8c3, serviceRbx0);
    at(0x1965e3, serviceSchoolA);
    at(0x196ea6, serviceSchoolB);
    at(0x1978b1, serviceSchoolC);
    at(0x8769cb, home8769cb);
    at(0x876a24, home876a24);
    at(0x876b8e, home876b8e);
    at(0x876d03, home876d03);
    at(0x876e13, home876e13);
    at(0x877037, home877037);
    at(0x7a0e64, home7a0e64);
    at(0x7a61a7, staffLabel);
    at(0x766a46, teacherLabel);
    // The package loader requests these hooks without a settings callback.
    CHECK(installed == 0);
    CHECK(status(Route::quality) == Availability::off);
    CHECK(status(Route::workforce) == Availability::off);
    // The image lacks the extra housing, warning and service signatures.
    // The warning failure must leave the four admission checks active.
    start_people(host);
    REQUIRE(installed == hooks.size());
    CHECK(status(Route::teachers) == Availability::ready);
    CHECK(status(Route::quality) == Availability::ready);
    CHECK(status(Route::passengers) == Availability::ready);
    CHECK(status(Route::passenger_warning) == Availability::failed);
    CHECK(status(Route::workforce) == Availability::failed);
    CHECK(status(Route::factory_staff) == Availability::failed);
    CHECK(status(Route::services) == Availability::failed);
    CHECK(status(Route::housing) == Availability::failed);
    start_people(host);
    CHECK(installed == hooks.size());
    std::vector<Byte> site(0x1000), definition(0xb00), store(0x100);
    put(site, 0x318, definition.data());
    put(site, 0x970, store.data());
    put(site, 0xeb4, .75f);
    put(site, 0xdec, 8);
    put(site, 0xdf0, 6);
    put(site, 0xc44, 1);
    put(site, 0xc5c, 2);
    put(definition, 0xa24, 3);
    put(definition, 0x3a8, store.data());
    put(store, 0x8c, 23.f);
    const auto saved = site;
    const int expected[]{std::bit_cast<int>(.75f),
                         std::bit_cast<int>(.75f),
                         23,
                         23,
                         24,
                         5,
                         2,
                         std::bit_cast<int>(.25f),
                         23,
                         23,
                         23,
                         23,
                         3,
                         3,
                         3,
                         3,
                         3,
                         3,
                         3,
                         3,
                         3,
                         3,
                         std::bit_cast<int>(3.f),
                         std::bit_cast<int>(3.f),
                         std::bit_cast<int>(3.f),
                         std::bit_cast<int>(23.f),
                         std::bit_cast<int>(23.f),
                         std::bit_cast<int>(23.f),
                         std::bit_cast<int>(23.f),
                         std::bit_cast<int>(23.f),
                         std::bit_cast<int>(23.f),
                         23,
                         16 * 256 + 8,
                         13 * 256 + 7};
    static_assert(std::size(expected) == std::tuple_size_v<decltype(hooks)>);
    for (unsigned i = 0; i < std::size(expected); ++i) {
        CAPTURE(i);
        CHECK(mbf_test_people(hooks[i], site.data(), i) == expected[i]);
    }
    put(store, 0x8c, 23.75f);
    for (unsigned i = 25; i < 31; ++i) {
        CAPTURE(i);
        CHECK(mbf_test_people(hooks[i], site.data(), i) == std::bit_cast<int>(23.75f));
    }
    CHECK(mbf_test_people(hooks[31], site.data(), 31) == 23);
    CHECK(site == saved);
}
} // namespace
