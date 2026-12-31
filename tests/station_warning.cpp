#include "native_people_hooks.hpp"
#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <tesmio_api.h>
#include <vector>
namespace mbf::native::station_warning {
bool install(const TsmHost&) noexcept;
}
using Kind = mbf::native::people::Kind;
namespace {
using Byte = unsigned char;
const void* active{};
void* hook{};
void quiet(const char*, ...) {}
} // namespace
extern "C" int mbf_people_limit(const void* site, int value, Kind kind) noexcept {
    return site == active && kind == Kind::passenger ? value + 50 : value;
}
extern "C" float mbf_test_warning(void*, void*, void*);
TEST_CASE("Station warning keeps both list lengths and uses the station limit before rounding") {
    using mbf::native::station_warning::install;
    std::vector<Byte> image(0xae9000), definition(0x400), store(0x90);
    int station{};
    auto* capacity = store.data();
    std::memcpy(definition.data() + 0x3a8, &capacity, sizeof capacity);
    TsmHost host{};
    host.structSize = sizeof(host);
    host.exeBase = image.data();
    host.exeSize = 0xae9000;
    host.log = quiet;
    host.installInlineHook = [](void*, void* entry, void**, const Byte*, size_t, const char*) {
        hook = entry;
        return 1;
    };
    constexpr Byte signature[]{0x48, 0x8B, 0x80, 0xA8, 0x03, 0x00, 0x00, 0xF3,
                               0x0F, 0x10, 0x80, 0x8C, 0x00, 0x00, 0x00};
    CHECK_FALSE(install(host));
    CHECK_FALSE(hook);
    std::memcpy(image.data() + 0x80ae1c, signature, sizeof signature);
    REQUIRE(install(host));
    REQUIRE(hook);
    CHECK_FALSE(install(host));
    const auto read = [&](float value) {
        std::memcpy(capacity + 0x8c, &value, sizeof value);
        return mbf_test_warning(hook, &station, definition.data());
    };
    CHECK(read(100.f) == 100.f);
    active = &station;
    CHECK(read(100.f) == 150.f);
    CHECK(static_cast<int>(read(100.f) * .95f) == 142);
    CHECK(read(100.5f) == 100.5f);
    CHECK(read(0.f) == 0.f);
    CHECK(read(16777216.f) == 16777216.f);
}
