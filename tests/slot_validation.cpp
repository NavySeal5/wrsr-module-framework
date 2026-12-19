#include "slot_validation.hpp"
#include <catch2/catch_test_macros.hpp>

#include <limits>

TEST_CASE("Validate module sizes before changing slot occupancy") {
    using mbf::check_slots;
    using enum mbf::SlotResult;
    REQUIRE(check_slots(6, 5) == fits);
    REQUIRE(check_slots(6, 4, 2) == fits);
    REQUIRE(check_slots(6, 4, 3) == insufficient_space);
    REQUIRE(check_slots(0, 0) == insufficient_space);
    REQUIRE(check_slots(6, 7) == invalid_occupancy);
    REQUIRE(check_slots(6, 2, 0) == invalid_request);
    constexpr auto limit = std::numeric_limits<std::uint32_t>::max();
    REQUIRE(check_slots(limit, limit - 1, 2) == insufficient_space);
}
