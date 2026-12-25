#include "maintenance_turn.hpp"
#include <catch2/catch_test_macros.hpp>
#include <vector>
using namespace mbf::maintenance;
using Offices = std::vector<Office>;

TEST_CASE("The building is held until each wanting office has scanned") {
    Hold hold;
    CHECK(hold.update(Offices{}, 250) == Turn::module);
    // Office 1 wants machine replacement. Office 2 wants reconstruction.
    CHECK(hold.update(Offices{{1, 10, false, true}, {2, 20, true, false}}, 250) == Turn::reconstruction);
    // Office 2 scans and does not take the building.
    CHECK(hold.update(Offices{{1, 11, false, true}, {2, 1, true, false}}, 250) == Turn::machines);
    CHECK(hold.update(Offices{{1, 1, false, true}, {2, 2, true, false}}, 250) == Turn::module);
    CHECK_FALSE(hold.expired());
}

TEST_CASE("An office without a wish does not hold the building") {
    Hold hold;
    CHECK(hold.update(Offices{{1, 10, false, false}}, 250) == Turn::module);
    CHECK(hold.update(Offices{{1, 1, false, false}}, 250) == Turn::module);
    // The scan before the wish does not count.
    CHECK(hold.update(Offices{{1, 2, true, false}}, 250) == Turn::reconstruction);
}

TEST_CASE("The time limit releases a hold and pauses do not count") {
    Hold hold;
    const Offices waiting{{1, 5, true, false}};
    // A long step counts as one second. A pause has no elapsed time.
    for (int i = 0; i < 239; ++i)
        REQUIRE(hold.update(waiting, 60'000) == Turn::reconstruction);
    for (int i = 0; i < 1000; ++i)
        REQUIRE(hold.update(waiting, 0) == Turn::reconstruction);
    CHECK_FALSE(hold.expired());
    CHECK(hold.update(waiting, 1000) == Turn::module);
    CHECK(hold.expired());
    CHECK(hold.update(waiting, 1000) == Turn::module);
}

TEST_CASE("A scan at zero wear does not release the building") {
    Hold hold;
    CHECK(hold.update(Offices{{1, 20, false, true, false}}, 250) == Turn::machines);
    CHECK(hold.update(Offices{{1, 1, false, true, false}}, 250) == Turn::machines);
    // The building has wear again. The next scan is an answer.
    CHECK(hold.update(Offices{{1, 2, false, true}}, 250) == Turn::machines);
    CHECK(hold.update(Offices{{1, 1, false, true}}, 250) == Turn::module);
}
