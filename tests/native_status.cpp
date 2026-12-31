#include "native_status.hpp"
#include <catch2/catch_test_macros.hpp>
using namespace mbf::native;
TEST_CASE("A cargo failure leaves unrelated effects available") {
    using A = Availability;
    report(Route::housing, false);
    report(Route::quality, true);
    report(Route::objects, true);
    report(Route::load, false);
    CHECK(availability("mbf:storage_capacity", "", "open", 3) == A::unknown);
    CHECK(availability("mbf:resident_capacity", "", "", 2) == A::failed);
    CHECK(availability("mbf:living_quality", "", "", 2) == A::ready);
    CHECK(availability("mbf:living_quality", "", "", 6) == A::unsupported);
    CHECK(availability("mbf:loading_speed", "", "vehicles", 8) == A::ready);
    CHECK(availability("mbf:loading_speed", "", "", 8) == A::partial);
    CHECK(availability("mbf:electricity_consumption", "heating", "", 6) == A::unsupported);
    CHECK(availability("other:custom", "", "", 6) == A::unknown);
    report(Route::treatment, true);
    report(Route::mines, true);
    report(Route::pollution, true);
    report(Route::direct_pollution, false);
    CHECK(availability("mbf:consumption", "", "", 0x61) == A::partial);
    CHECK(availability("mbf:production", "", "", 0x62) == A::unsupported);
    CHECK(availability("mbf:production", "", "", 7) == A::ready);
    CHECK(availability("mbf:pollution_production", "", "", 2) == A::partial);
    CHECK(status_text(A::failed) == L"Binding failed");
}
