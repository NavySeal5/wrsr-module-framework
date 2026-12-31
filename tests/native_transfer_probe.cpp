#include <catch2/catch_test_macros.hpp>
namespace {
int station{}, row{}, vehicle{};
}
extern "C" {
void* mbf_unload_resume{};
void* mbf_waste_unload_resume{};
float mbf_test_transfer(const void*, const void*, unsigned, float, const void*);
float mbf_cabin_unload(const void* building, const void* slot, unsigned route, float amount,
                       const void* current) noexcept {
    if (building != &station || slot != (route < 2 ? &row : nullptr) || current != &vehicle)
        return 0;
    return amount * static_cast<float>(route + 2);
}
}
TEST_CASE("Cabin unload hooks forward the current station and slot and change only the local budget") {
    for (unsigned route : {1u, 5u}) {
        CAPTURE(route);
        CHECK(mbf_test_transfer(&station, &row, route, 4, &vehicle) == 4 * (route + 2));
    }
}
