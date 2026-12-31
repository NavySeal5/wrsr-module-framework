#include "grid.hpp"
#include "waste_bins.hpp"
#include <array>
#include <bit>
#include <catch2/catch_test_macros.hpp>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <tesmio_api.h>
#include <vector>

TEST_CASE("Only new positive waste requests receive the building ratio") {
    using mbf::native::waste::scale_request;
    CHECK(scale_request(4, .75) == 3);
    CHECK(scale_request(4, 1.5) == 6);
    CHECK(scale_request(4, 0) == 0);
    CHECK(scale_request(-4, 2) == -4);
    CHECK(scale_request(4, -1) == 4);
    CHECK(scale_request(4, std::numeric_limits<double>::max()) == 4);
}

extern "C" int mbf_test_air(int channel);
TEST_CASE("Air deposits use the source register for each verified caller and preserve the other channel") {
    using namespace mbf::native::waste;
    CHECK(air_source(0x15dd53, 11, 22, 0x341) == 22);
    CHECK(air_source(0x181829, 11, 22, 0x341) == 33);
    CHECK(air_source(0x181829, 11, 22, 0x120) == 0);
    for (auto caller : {0x1c9fa1, 0x1e9bca, 0x1e9d0c})
        CHECK(air_source(caller, 11, 22, 0x341) == 11);
    CHECK(air_source(0x4fc07c, 11, 22, 0x341) == 0);
    CHECK(air_source(0x18182a, 11, 22, 0x341) == 0);
    CHECK(mbf_test_air(0) == 88);
    CHECK(mbf_test_air(1) == 66);
}
extern "C" float mbf_test_direct(float original, std::uint64_t request, int useHelper);
TEST_CASE("Only fresh direct generation receives a factor before native distribution") {
    using namespace mbf::native::waste;
    const auto apply = [](Address caller, float original, double ratio) {
        return mbf_test_direct(original, direct_request(caller, original, ratio), 0);
    };
    for (auto caller : directReturns) {
        CAPTURE(caller);
        const bool home = caller == 0x87cf7d;
        const float input = home ? -1.f : 2.f;
        CHECK(apply(caller, input, 1) == input);
        CHECK(apply(caller, input, 1.5) == (home ? 1.5f : 3.f));
        CHECK(apply(caller, input, .5) == (home ? .5f : 1.f));
        // A return of -2 means that the assembly selected native cleanup.
        CHECK(apply(caller, input, 0) == -2.f);
        CHECK(apply(caller, input, -1) == input);
        CHECK(apply(caller, input, std::numeric_limits<double>::infinity()) == input);
        CHECK(apply(caller, input, std::numeric_limits<double>::max()) == input);
        CHECK(apply(caller, 0, 2) == 0);
        CHECK(apply(caller, -2, 2) == -2);
        CHECK(apply(caller + 1, input, 0) == input);
    }
    CHECK(apply(0x196731, -1, 2) == -1);
    CHECK(apply(0x87cf7d, 2, 2) == 2);
    CHECK(mbf_test_direct(2.f, 0, 1) == 2.f);
    CHECK(mbf_test_direct(-1.f, 0, 1) == -1.f);
}
namespace mbf::native {
bool add_removal(std::uintptr_t, std::uintptr_t, std::string_view,
                 std::uintptr_t (*)(std::uintptr_t, std::uintptr_t),
                 void (*)(std::uintptr_t, std::uintptr_t, std::uintptr_t, float), bool commit = true);
void start_waste_probe(const TsmHost&, int) noexcept;
} // namespace mbf::native
namespace {
using Address = std::uintptr_t;
using Byte = unsigned char;
using Call = void (*)(Address, Address, Address, float);
Call probe{};
using Production = void (*)(Address, Address, float, Address);
Production productionProbe{};
int productionCalls{};
Byte* appended{};
std::string logText;
int calls{};
std::array<Address, 3> received{};
float receivedFactor{};
struct Entry {
    Address resource;
    float mass;
    unsigned reserved;
};
using Table = std::array<Entry, 10>;
Table* destination{};
void original(Address world, Address building, Address input, float factor) {
    ++calls;
    received = {world, building, input};
    receivedFactor = factor;
    if (destination) {
        (*destination)[1].mass += 0.25F;
        std::memset(reinterpret_cast<void*>(input), 0, 24);
    }
}
template <class T> void put(Byte* location, T value) {
    std::memcpy(location, &value, sizeof(value));
}
void range(Byte* at, void* data, size_t length) {
    put(at, data);
    put(at + 8, static_cast<Byte*>(data) + length);
}
void queue_waste(Address world, Address building, float factor, Address work) {
    ++productionCalls;
    received = {world, building, work};
    receivedFactor = factor;
    if (appended)
        range(std::bit_cast<Byte*>(work) + 0x38, appended, 2 * 0x38);
}
void log_line(const char* fmt, ...) {
    char line[512]{};
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(line, sizeof(line), fmt, args);
    va_end(args);
    logText += line;
    logText += '\n';
}
} // namespace
TEST_CASE("Removal submits one game-owned mixture even when the game stores nothing") {
    using mbf::native::add_removal;
    std::vector<Byte> worldData(0x12140);
    const auto world = reinterpret_cast<Address>(worldData.data());
    std::array<Byte, 0x11c0> plant{};
    put(plant.data(), 39u);
    const auto building = reinterpret_cast<Address>(plant.data());
    std::array<std::array<char, 24>, 10> labels{};
    Table reference{};
    for (size_t i = 0; i < reference.size(); ++i) {
        std::snprintf(labels[i].data(), labels[i].size(), "%s", mbf::waste_types::names[i]);
        reference[i].resource = reinterpret_cast<Address>(labels[i].data());
    }
    range(worldData.data() + 0x12130, reference.data(), sizeof(reference));

    static Table gameCopy;
    static unsigned copies, deposits;
    copies = deposits = 0;
    const auto copy = +[](Address to, Address from) -> Address {
        ++copies;
        std::array<Address, 3> buffer{};
        std::memcpy(&buffer, reinterpret_cast<void*>(from), sizeof(buffer));
        REQUIRE(buffer[1] - buffer[0] == sizeof(gameCopy));
        REQUIRE(buffer[2] == buffer[1]);
        std::memcpy(&gameCopy, reinterpret_cast<void*>(buffer[0]), sizeof(gameCopy));
        buffer[0] = reinterpret_cast<Address>(gameCopy.data());
        buffer[1] = buffer[2] = buffer[0] + sizeof(gameCopy);
        std::memcpy(reinterpret_cast<void*>(to), &buffer, sizeof(buffer));
        return to;
    };
    static Address lastWorld, lastBuilding;
    const auto deposit = +[](Address w, Address b, Address input, float factor) {
        ++deposits;
        lastWorld = w;
        lastBuilding = b;
        CHECK(factor == -1.F);
        Address storage{};
        std::memcpy(&storage, reinterpret_cast<void*>(input), sizeof(storage));
        CHECK(storage == reinterpret_cast<Address>(gameCopy.data()));
        // The game can release the input and leave every bin unchanged.
        std::memset(reinterpret_cast<void*>(input), 0, 3 * sizeof(Address));
    };
    for (const auto* bad : {"", "waste_steel:0", "waste_steel:-2", "waste_steel:nan", "waste_other:inf",
                            "iron:1", "waste_steel:1,", "waste_steel:1,waste_steel:2", "waste_other:1x"})
        CHECK_FALSE(add_removal(world, building, bad, copy, deposit));
    constexpr auto recipe = "waste_steel:0.075,waste_other:0.025";
    CHECK_FALSE(add_removal(world, 0, recipe, copy, deposit));
    CHECK_FALSE(add_removal(world, building, recipe, nullptr, deposit));
    CHECK_FALSE(add_removal(world, building, recipe, copy, nullptr));
    CHECK_FALSE(add_removal(
        world, building, recipe, [](Address to, Address) { return to; }, deposit));
    const auto resource = reference[0].resource;
    reference[0].resource = reference[1].resource;
    CHECK_FALSE(add_removal(world, building, recipe, copy, deposit));
    reference[0].resource = resource;
    CHECK(add_removal(world, building, recipe, copy, deposit, false));
    CHECK(copies == 0);
    CHECK(deposits == 0);

    // No bin or stand. The game decides what to do with the load.
    REQUIRE(add_removal(world, building, recipe, copy, deposit));
    CHECK(copies == 1);
    CHECK(deposits == 1);
    CHECK(lastWorld == world);
    CHECK(lastBuilding == building);
    for (size_t i = 0; i < reference.size(); ++i) {
        CHECK(gameCopy[i].resource == reference[i].resource);
        CHECK(gameCopy[i].mass == (i == 1 ? 0.075F : i == 8 ? 0.025F : 0.F));
    }

    // A full internal bin does not block or repeat the request.
    auto full = reference;
    full[8].mass = 6.5F;
    std::array<Byte, 0xe0> bin{};
    range(plant.data() + 0x970, bin.data(), bin.size());
    put(bin.data() + 0x88, 6u);
    put(bin.data() + 0x8c, 6.5F);
    put(bin.data() + 0x90, 17u);
    range(bin.data(), full.data(), sizeof(full));
    REQUIRE(add_removal(world, building, "waste_other:25", copy, deposit));
    CHECK(copies == 2);
    CHECK(deposits == 2);
    CHECK(gameCopy[8].mass == 25.F);
    CHECK(full[8].mass == 6.5F);
}

TEST_CASE("Waste observation chains once and compares both local and nearby bins") {
    std::vector<Byte> image(0xae9000);
    TsmHost host{};
    host.exeBase = image.data();
    host.exeSize = image.size();
    host.log = log_line;
    host.installInlineHook = [](void* target, void* replacement, void** previous, const Byte* expected,
                                size_t n, const char*) {
        if (n != 14 || std::memcmp(target, expected, n) != 0)
            return 0;
        std::memcpy(previous, expected + 6, sizeof(void*));
        if (*previous == reinterpret_cast<void*>(&queue_waste))
            productionProbe = reinterpret_cast<Production>(replacement);
        else
            probe = reinterpret_cast<Call>(replacement);
        return 1;
    };
    using mbf::native::start_waste_probe;
    start_waste_probe(host, 39);
    REQUIRE_FALSE(probe);
    constexpr Byte addition[]{0xf3, 0x41, 0x0f, 0x10, 0x44, 0xcd, 0x08, 0xf3, 0x41, 0x0f, 0x58,
                              0x44, 0xca, 0x08, 0xf3, 0x41, 0x0f, 0x11, 0x44, 0xca, 0x08};
    std::memcpy(image.data() + 0x1b2826, addition, sizeof(addition));
    start_waste_probe(host, 39);
    REQUIRE_FALSE(probe);
    auto* entry = image.data() + 0x1b1d80;
    entry[0] = 0xff;
    entry[1] = 0x25;
    put(entry + 6, &original);
    entry[14] = entry[15] = 0x90;
    auto* industrial = image.data() + 0x1a9820;
    std::memcpy(industrial, entry, 16);
    put(industrial + 6, &queue_waste);
    constexpr Byte scale[]{0x0f, 0x28, 0xc6, 0xf3, 0x41, 0x0f, 0x59, 0x44,
                           0xca, 0x08, 0xf3, 0x0f, 0x11, 0x44, 0x24, 0x38};
    constexpr Byte append[]{0xe8, 0x20, 0xfe, 0x06, 0x00};
    std::memcpy(image.data() + 0x1a99f2, scale, sizeof(scale));
    std::memcpy(image.data() + 0x1aa3cb, append, sizeof(append));
    start_waste_probe(host, -1);
    REQUIRE_FALSE(probe);
    start_waste_probe(host, 39);
    REQUIRE(probe);
    REQUIRE(productionProbe);
    char names[][24] = {"waste_gravel", "waste_steel",    "waste_aluminium", "waste_plastic", "waste_bio",
                        "fertiliser",   "waste_burnable", "waste_toxic",     "waste_other",   "waste_ash"};
    Table reference{};
    for (size_t i = 0; i < reference.size(); ++i)
        reference[i].resource = reinterpret_cast<Address>(names[i]);
    auto world = reinterpret_cast<Address>(image.data() + 0xa1ef20);
    range(image.data() + 0xa1ef20 + 0x12130, reference.data(), sizeof(reference));
    std::array<Byte, 0x11c0> plant{}, stand{};
    std::array<Byte, 0xe0> bin{}, shared{};
    Table local = reference, remote = reference, parts = reference;
    auto setup = [](auto& site, unsigned id, auto& store, unsigned kind, Table& contents) {
        put(site.data(), id);
        range(site.data() + 0x970, store.data(), store.size());
        put(store.data() + 0x88, kind);
        put(store.data() + 0x8c, 24.5F);
        put(store.data() + 0x90, 17u);
        range(store.data(), contents.data(), sizeof(contents));
    };
    setup(plant, 39, bin, 6, local);
    setup(stand, 30, shared, 5, remote);
    auto source = reinterpret_cast<Address>(plant.data());
    auto nearby = stand.data();
    range(plant.data() + 0x1140, &nearby, sizeof(nearby));
    std::array<Byte, 24> temporary{};
    auto input = reinterpret_cast<Address>(temporary.data());
    parts[1].mass = 0.125F;
    logText.clear();
    probe(world, reinterpret_cast<Address>(stand.data()), input, 2);
    REQUIRE(calls == 1);
    REQUIRE(logText.find("calls=1 worldMismatch=0 unreadable=0 other=1 matched=0 result=other source=30") !=
            std::string::npos);
    REQUIRE(logText.find("event=") == std::string::npos);
    destination = &remote;
    range(temporary.data(), parts.data(), sizeof(parts));
    probe(world, source, input, 2);
    REQUIRE(calls == 2);
    REQUIRE(received == std::array<Address, 3>{world, source, input});
    REQUIRE(receivedFactor == 2);
    REQUIRE(logText.find("input waste_steel=0.125") != std::string::npos);
    REQUIRE(logText.find(
                "destination=30 slot=0 kind=5 capacity=24.5 waste_steel before=0 after=0.25 delta=0.25") !=
            std::string::npos);
    REQUIRE(local[1].mass == 0);
    destination = &local;
    range(temporary.data(), parts.data(), sizeof(parts));
    probe(world, source, input, 2);
    REQUIRE(calls == 3);
    REQUIRE(logText.find("destination=39 slot=0 kind=6") != std::string::npos);
    destination = nullptr;
    probe(world, source, 1, 1);
    REQUIRE(calls == 4);
    REQUIRE(logText.find("input=0 bins=1") != std::string::npos);
    probe(0, source, 0, 1);
    probe(world, 1, 0, 1);
    REQUIRE(logText.find("calls=5 worldMismatch=1 unreadable=0 other=1 matched=3 result=world source=-1") !=
            std::string::npos);
    REQUIRE(logText.find("calls=6 worldMismatch=1 unreadable=1 other=1 matched=3 result=unreadable") !=
            std::string::npos);
    for (int i = 0; i < 125; ++i)
        probe(world, source, 0, 1);
    REQUIRE(calls == 131);
    REQUIRE(logText.find("calls=131 worldMismatch=1 unreadable=1 other=1 matched=128") != std::string::npos);
    REQUIRE(logText.find("trace limit reached") != std::string::npos);
    REQUIRE(logText.find("event=65") == std::string::npos);
    logText.clear();
    std::array<Byte, 0x50> work{};
    std::array<Byte, 0x38> old{};
    std::array<Byte, 0x70> records{};
    range(work.data() + 0x38, old.data(), old.size());
    parts[0].mass = 0.2F;
    parts[1].mass = 0.1F;
    parts[8].mass = 0.7F;
    range(records.data() + 0x38 + 8, parts.data(), sizeof(parts));
    put(records.data() + 0x38 + 0x20, source);
    appended = records.data();
    const auto context = reinterpret_cast<Address>(work.data());
    productionProbe(world, source, 3.5F, context);
    REQUIRE(productionCalls == 1);
    REQUIRE(received == std::array<Address, 3>{world, source, context});
    REQUIRE(receivedFactor == 3.5F);
    REQUIRE(logText.find("calls=1 worldMismatch=0 unreadable=0 other=0 matched=1") != std::string::npos);
    REQUIRE(logText.find("path=production") != std::string::npos);
    REQUIRE(logText.find("production=1 source=39 factor=3.5 appended=1") != std::string::npos);
    REQUIRE(logText.find("destination=39 waste_gravel queued=0.2") != std::string::npos);
    REQUIRE(logText.find("destination=39 waste_steel queued=0.1") != std::string::npos);
    REQUIRE(logText.find("destination=39 waste_other queued=") != std::string::npos);
    appended = nullptr;
    productionProbe(world, source, 3.5F, context);
    REQUIRE(logText.find("production=2 source=39 factor=3.5 appended=0") != std::string::npos);
    productionProbe(world, source, 3.5F, 0);
    REQUIRE(logText.find("production=3 source=39 invalid list") != std::string::npos);
    REQUIRE(productionCalls == 3);
}
