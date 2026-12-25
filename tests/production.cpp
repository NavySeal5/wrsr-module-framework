#include "production.hpp"
#include "mirrored_asset.hpp"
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
uint32_t other_source(const void*, const char*, double, double, uint32_t, MbfProductionValues*) {
    return MBF_OK;
}
std::string received;
uint32_t record_source(const void*, const char* asset, double, double, uint32_t, MbfProductionValues*) {
    received = asset;
    return MBF_OK;
}
} // namespace

TEST_CASE("The mirror prefix is removed one time and only from the start") {
    using mbf::base_asset;
    using mbf::is_mirrored;
    static_assert(base_asset("MIRRORZ_a") == "a");
    CHECK(base_asset("MIRRORZ_9100000031/mbf_transformer") == "9100000031/mbf_transformer");
    CHECK(base_asset("MIRRORZ_MIRRORZ_a") == "MIRRORZ_a");
    for (const auto* name : {"", "a", "MIRRORZ_", "MIRRORZ", "a_MIRRORZ_b", "mirrorz_a", " MIRRORZ_a"}) {
        CHECK_FALSE(is_mirrored(name));
        CHECK(base_asset(name) == name);
    }
}

TEST_CASE("A mirrored asset uses the source of its base asset unless it has its own") {
    Sources sources;
    REQUIRE(sources.add("a", record_source) == MBF_OK);
    CHECK(sources.find("MIRRORZ_a") == &record_source);
    CHECK_FALSE(sources.find("MIRRORZ_b"));
    CHECK_FALSE(sources.find("MIRRORZ_MIRRORZ_a"));
    MbfProductionValues out{sizeof(out), 7, 7, 7};
    REQUIRE(sources.query(nullptr, "MIRRORZ_a", 0, 0, MBF_PRODUCTION_TICK, out));
    CHECK(received == "MIRRORZ_a");
    // Registration is exact in the two orders.
    REQUIRE(sources.add("MIRRORZ_a", source) == MBF_OK);
    CHECK(sources.add("MIRRORZ_a", source) == MBF_DUPLICATE);
    CHECK(sources.find("MIRRORZ_a") == &source);
    CHECK(sources.find("a") == &record_source);
    REQUIRE(sources.add("MIRRORZ_c", other_source) == MBF_OK);
    CHECK_FALSE(sources.find("c"));
    REQUIRE(sources.add("c", source) == MBF_OK);
    CHECK(sources.find("MIRRORZ_c") == &other_source);
    CHECK(sources.find("c") == &source);
}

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
