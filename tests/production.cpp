#include "production.hpp"
#include <catch2/catch_test_macros.hpp>
#include <limits>
#include <string>

namespace {
using mbf::production::Sources;
double value = 2;
uint32_t status = MBF_OK;
uint32_t source(const void*, const char*, double, double, uint32_t purpose, MbfProductionValues* out) {
    if (purpose == MBF_PRODUCTION_TICK)
        out->amount = value;
    else
        out->shownOutput = value;
    return status;
}
} // namespace

TEST_CASE("Register one source for each asset during startup") {
    Sources sources;
    CHECK(sources.add(nullptr, source) == MBF_INVALID);
    CHECK(sources.add("", source) == MBF_INVALID);
    CHECK(sources.add(std::string(128, 'a').c_str(), source) == MBF_INVALID);
    CHECK(sources.add("a", nullptr) == MBF_INVALID);
    CHECK(sources.add("a", source) == MBF_OK);
    CHECK(sources.add("a", source) == MBF_DUPLICATE);
    CHECK(sources.find("a") == &source);
    CHECK_FALSE(sources.find("b"));
    sources.seal();
    CHECK(sources.add("b", source) == MBF_DENIED);
}

TEST_CASE("Invalid results keep the native values") {
    Sources sources;
    REQUIRE(sources.add("a", source) == MBF_OK);
    MbfProductionValues out{sizeof(out), 7, 7, 7};
    value = 1.5;
    status = MBF_OK;
    CHECK_FALSE(sources.query(nullptr, "b", 0, 0, MBF_PRODUCTION_TICK, out));
    REQUIRE(sources.query(nullptr, "a", 0, 0, MBF_PRODUCTION_TICK, out));
    CHECK(out.amount == 1.5);
    CHECK(out.shownInput == 1);
    for (const double bad :
         {-1., std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()}) {
        value = bad;
        out = {sizeof(out), 7, 7, 7};
        CHECK_FALSE(sources.query(nullptr, "a", 0, 0, MBF_PRODUCTION_TICK, out));
        CHECK(out.amount == 7);
    }
    value = 1;
    status = MBF_DENIED;
    CHECK_FALSE(sources.query(nullptr, "a", 0, 0, MBF_PRODUCTION_DISPLAY, out));
}
