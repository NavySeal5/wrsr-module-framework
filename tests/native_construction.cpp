#include "installation_bill.hpp"
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <tesmio_api.h>
#include <vector>
namespace mbf::native {
void start_construction_probe(const TsmHost&, const char*) noexcept;
void sample_construction(uint64_t) noexcept;
} // namespace mbf::native
namespace {
using A = uintptr_t;
using B = unsigned char;
std::string lines;
int calls{};
void log_line(const char* fmt, ...) {
    char s[512]{};
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(s, sizeof(s), fmt, args);
    va_end(args);
    lines += s;
    lines += '\n';
}
void add(A, A o, A b, float v, B a, B c) {
    ++calls;
    if (v != 4.5F || a != 1 || c != 0)
        return;
    auto link = [](A base, size_t off, A item) {
        A p = base + off + 32;
        std::array<A, 2> range{p, p + 8};
        std::memcpy(reinterpret_cast<void*>(base + off), range.data(), 16);
        std::memcpy(reinterpret_cast<void*>(p), &item, 8);
    };
    link(b, 0x880, o);
    link(o, 0xf90, b);
}
using Add = decltype(&add);
Add hook{};
void start(A, A b, B kind, B search) {
    if (!kind && search)
        reinterpret_cast<B*>(b)[0x879] = 1;
    ++calls;
}
void drop(A, A o, A b) {
    std::memset(reinterpret_cast<void*>(o + 0xf90), 0, 16);
    std::memset(reinterpret_cast<void*>(b + 0x880), 0, 16);
    ++calls;
}
decltype(&start) onStart{};
decltype(&drop) onDrop{};
} // namespace
TEST_CASE("Construction trace filters by asset and observes both sides of assignment") {
    std::vector<B> exe(0xae9000);
    TsmHost h{};
    h.exeBase = exe.data();
    h.exeSize = exe.size();
    h.log = log_line;
    h.installInlineHook = [](void*, void* replacement, void** previous, const B* bytes, size_t n,
                             const char*) {
        if (n != 14)
            return 0;
        std::memcpy(previous, bytes + 6, 8);
        if (*previous == reinterpret_cast<void*>(&start))
            onStart = reinterpret_cast<decltype(&start)>(replacement);
        else if (*previous == reinterpret_cast<void*>(&drop))
            onDrop = reinterpret_cast<decltype(&drop)>(replacement);
        else
            hook = reinterpret_cast<Add>(replacement);
        return 1;
    };
    B jump[]{0xff, 0x25, 0, 0, 0, 0};
    auto chain = [&](size_t offset, auto fn) {
        std::memcpy(exe.data() + offset, jump, 6);
        std::memcpy(exe.data() + offset + 6, &fn, 8);
        exe[offset + 14] = exe[offset + 15] = 0x90;
    };
    chain(0x17a5e0, add);
    chain(0x17acb0, drop);
    chain(0x1c1a50, start);
    mbf::native::start_construction_probe(h, "plant");
    REQUIRE(hook);
    REQUIRE(onStart);
    REQUIRE(onDrop);
    REQUIRE(lines.find("start=1 assign=1 release=1") != std::string::npos);
    A world = reinterpret_cast<A>(exe.data() + 0xa1ef20);
    std::array<B, 0x1200> target{}, office{};
    std::array<char, 64> asset{"other"};
    A b = reinterpret_cast<A>(target.data()), o = reinterpret_cast<A>(office.data()),
      def = reinterpret_cast<A>(asset.data());
    std::memcpy(target.data() + 0x318, &def, 8);
    lines.clear();
    hook(world, o, b, 1, 0, 0);
    REQUIRE(lines.empty());
    std::memcpy(asset.data(), "plant", 6);
    hook(world, o, b, 4.5F, 1, 0);
    REQUIRE(calls == 2);
    REQUIRE(lines.find("forward=-1 reverse=-1") != std::string::npos);
    REQUIRE(lines.find("forward=0 reverse=0") != std::string::npos);
    std::array<A, 2> slots{b, 0};
    A first = reinterpret_cast<A>(slots.data());
    std::array<A, 2> bounds{first, first + 16};
    std::memcpy(exe.data() + 0xa1ef20 + 0x11bb8, bounds.data(), 16);
    mbf::native::sample_construction(100);
    REQUIRE(lines.find("discovered id=0") != std::string::npos);
    onStart(world, b, 0, 1);
    REQUIRE(target[0x879] == 1);
    onDrop(world, o, b);
    REQUIRE(calls == 4);
    REQUIRE(lines.find("after office=0 targets=0") != std::string::npos);
    lines.clear();
    mbf::native::sample_construction(400);
    REQUIRE(lines.find("active=1") != std::string::npos);
    lines.clear();
    mbf::native::sample_construction(650);
    REQUIRE(lines.empty());
    target[0x879] = 0;
    mbf::native::sample_construction(950);
    REQUIRE(lines.find("active=0") != std::string::npos);
    slots = {0, b};
    target[0] = 1;
    target[0x879] = 1;
    mbf::native::sample_construction(1300);
    REQUIRE(lines.find("discovered id=1") != std::string::npos);
}

TEST_CASE("A native bill needs all work and each material") {
    using namespace mbf::native::installation;
    mbf::grid::Recipe recipe{3.6F, {{"steel", 0.9F}, {"bricks", 2}}};
    Bill bill{{5, 0, 3.6F}, {7, 0.9F, 0.9F}, {8, 1, 2}};
    auto state = [&]() {
        return inspect(bill, 5, recipe, [](uintptr_t id, const std::string& name) {
            return (id == 7 && name == "steel") || (id == 8 && name == "bricks");
        });
    };
    CHECK(state() == Status::working);
    bill[0].supplied = 3.6F;
    CHECK(state() == Status::working);
    bill[2].supplied = 2;
    CHECK(state() == Status::finished);
    bill[1].resource = 8;
    CHECK(state() == Status::other);
    bill[1].resource = 7;
    bill[1].required = 1;
    CHECK(state() == Status::other);
    bill[1].required = 0.9F;
    bill[0].supplied = std::numeric_limits<float>::quiet_NaN();
    CHECK(state() == Status::other);
    bill.pop_back();
    CHECK(state() == Status::other);
}

TEST_CASE("A native bill has the native labour limit and exact materials") {
    using namespace mbf::native::installation;
    mbf::grid::Recipe recipe{8, {{"steel", 2}}};
    Bill bill{{5, 0, 8}, {7, 2, 2}};
    auto state = [&]() {
        return inspect(bill, 5, recipe,
                       [](uintptr_t id, const std::string& name) { return id == 7 && name == "steel"; });
    };
    CHECK(state() == Status::working);
    bill[0].supplied = 7.99998474F;
    CHECK(state() == Status::finished);
    bill[0].supplied = 7.99F;
    CHECK(state() == Status::working);
    bill[0].supplied = 8;
    bill[1].supplied = 1.99998474F;
    CHECK(state() == Status::working);
}

TEST_CASE("Native funded completion accepts only one currency and the same finished work") {
    using namespace mbf::native::installation;
    const JobKey job{14, 21, 33};
    mbf::grid::Recipe recipe{8, {{"steel", 2}}};
    Bill bill{{5, 8, 8}, {7, 1.94F, 2}};
    uint16_t flags = 1;
    SECTION("Boiler at fast speed") {}
    SECTION("Workforce with the other currency and a single work increment") {
        recipe = {2, {{"steel", 0.2F}}};
        bill = {{5, 2, 2}, {7, 0, 0.2F}};
        flags = 0x100;
    }
    const auto state = [&]() {
        return inspect(bill, 5, recipe,
                       [](uintptr_t id, const std::string& name) { return id == 7 && name == "steel"; });
    };
    REQUIRE(state() == Status::working);
    FundedCompletion funded;
    CHECK_FALSE(funded.take(job, state(), bill));
    CHECK_FALSE(funded.record(job, 0, state(), bill));
    CHECK_FALSE(funded.record(job, 0x101, state(), bill));
    CHECK_FALSE(funded.record(job, 2, state(), bill));
    CHECK_FALSE(funded.record({}, flags, state(), bill));
    REQUIRE(funded.record(job, flags, state(), bill));
    CHECK(funded.take(job, state(), bill));
    CHECK_FALSE(funded.take(job, state(), bill));
    for (auto changed : {JobKey{15, 21, 33}, JobKey{14, 22, 33}, JobKey{14, 21, 34}}) {
        REQUIRE(funded.record(job, flags, state(), bill));
        CHECK_FALSE(funded.take(changed, state(), bill));
        CHECK_FALSE(funded.take(job, state(), bill));
    }
    REQUIRE(funded.record(job, flags, state(), bill));
    bill[1].supplied += 0.01F;
    CHECK_FALSE(funded.take(job, state(), bill));
    REQUIRE(funded.record(job, flags, state(), bill));
    CHECK_FALSE(funded.record(job, 0, state(), bill));
    CHECK_FALSE(funded.take(job, state(), bill));
    bill[0].supplied = 0.9999F * recipe.days;
    CHECK(funded.record(job, flags, state(), bill));
    bill[0].supplied = std::nextafter(bill[0].supplied, 0.0F);
    CHECK_FALSE(funded.record(job, flags, state(), bill));
    bill[0].supplied = std::numeric_limits<float>::quiet_NaN();
    CHECK_FALSE(funded.record(job, flags, state(), bill));
    bill[0].supplied = recipe.days;
    bill[1].resource = 8;
    CHECK_FALSE(funded.record(job, flags, state(), bill));
}
