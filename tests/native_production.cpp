#include "native_production.hpp"
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <limits>
#include <vector>
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace {
using namespace mbf::native::production;
using Byte = unsigned char;
// Synthetic building and definition records.
struct Building {
    std::vector<Byte> definition = std::vector<Byte>(0x900), object = std::vector<Byte>(0x1400);
    std::array<Row, 2> input{{{&input, 8.4F, 3}, {&definition, 1, 4}}};
    std::array<Row, 1> output{{{&output, 10500, 5}}};
    explicit Building(const char* asset) {
        std::memcpy(definition.data(), asset, std::strlen(asset) + 1);
        put(definition, 0x898, List{input.data(), input.data() + 2, input.data() + 2});
        put(definition, 0x8C8, List{output.data(), output.data() + 1, output.data() + 1});
        put(object, 0x318, definition.data());
        put(object, 0x320 + 48, 12.F);
        put(object, 0x320 + 56, -30.F);
    }
    template <class T> static void put(std::vector<Byte>& at, std::size_t offset, const T& value) {
        std::memcpy(at.data() + offset, &value, sizeof(value));
    }
    const List* list(std::size_t offset) const {
        return reinterpret_cast<const List*>(definition.data() + offset);
    }
};
const void* accepted{};
int queries{};
double factor = 2, shownOutput = 1.5;
uint32_t source(const void* building, const char*, double x, double z, uint32_t, MbfProductionValues* out) {
    ++queries;
    out->amount = factor;
    out->shownInput = .5;
    out->shownOutput = shownOutput;
    return building == accepted && x == 12 && z == -30 ? MBF_OK : MBF_NOT_FOUND;
}

// Part of the test program. The hook helper accepts only the code of a loaded image.
Byte storage[0xAE9000];
Byte* const image = storage;
int hooks{};
void* mineDetour{};
void* recipeDetour{};
void* treatmentDetour{};
void* electricityDetour{};
void (*minePrevious)(void*, void*){};
// Synthetic recipe result: a vector of entries with a 0x28 byte stride.
struct Entry {
    float amount;
    std::uint32_t pad0;
    const void* resource;
    std::array<Byte, 0x18> pad1;
};
static_assert(sizeof(Entry) == 0x28);
struct Result {
    std::vector<Entry> entries;
    std::array<Byte, 0x18> object{};
    explicit Result(std::vector<Entry> values) : entries(std::move(values)) {
        bind(entries.data(), entries.data() + entries.size());
    }
    Result() = default;
    void bind(Entry* first, Entry* last) {
        std::memcpy(object.data() + 0x8, &first, sizeof(first));
        std::memcpy(object.data() + 0x10, &last, sizeof(last));
    }
};
const int power{}, coal{};
// Electricity input, coal input and electricity output.
Result recipe_result(float amount) {
    return Result({{-10 * amount, 0, &power, {}}, {-5 * amount, 0, &coal, {}}, {3 * amount, 0, &power, {}}});
}
Result* recipeTarget{};
void* native_recipe(void*, void*, void*, float amount) {
    *recipeTarget = recipe_result(amount);
    return recipeTarget;
}
void* native_electricity(void*, void*, void*) {
    // The mine value depends on time only.
    recipeTarget->entries[0].amount = -8;
    return recipeTarget;
}
int bind(void* entry, void* detour, void** previous, const unsigned char*, size_t, const char*) {
    ++hooks;
    *previous = image;
    if (entry == image + recipeRva) {
        recipeDetour = detour;
        *previous = reinterpret_cast<void*>(&native_recipe);
    }
    if (entry == image + treatmentRva) {
        treatmentDetour = detour;
        *previous = reinterpret_cast<void*>(&native_recipe);
    }
    if (entry == image + mineElectricityRva) {
        electricityDetour = detour;
        *previous = reinterpret_cast<void*>(&native_electricity);
    }
    if (entry == image + mineTickRva) {
        mineDetour = detour;
        *previous = reinterpret_cast<void*>(minePrevious);
    }
    return 1;
}
unsigned char* relays(unsigned char*, size_t) {
    // Inside the synthetic image, which keeps each distance short.
    static std::size_t next{};
    return image + 0x900000 + 16 * next++;
}
void quiet(const char*, ...) {}
void call(unsigned site, unsigned target) {
    image[site] = 0xE8;
    const auto relative = static_cast<std::int32_t>(target - site - 5);
    std::memcpy(image + site + 1, &relative, sizeof(relative));
}
void fixture() {
    std::memset(image, 0, 0xAE9000);
    constexpr Byte entry[]{0x48, 0x8B, 0xC4, 0xF3, 0x0F, 0x11, 0x58, 0x20,
                           0x4C, 0x89, 0x40, 0x18, 0x48, 0x89, 0x50, 0x10};
    std::memcpy(image + recipeRva, entry, sizeof(entry));
    constexpr Byte treatment[]{0x48, 0x8B, 0xC4, 0xF3, 0x0F, 0x11, 0x58, 0x20,
                               0x48, 0x89, 0x50, 0x10, 0x55, 0x53, 0x56, 0x57};
    std::memcpy(image + treatmentRva, treatment, sizeof(treatment));
    constexpr Byte mine[]{0x48, 0x8B, 0xC4, 0x57, 0x41, 0x56, 0x41, 0x57,
                          0x48, 0x81, 0xEC, 0x20, 0x01, 0x00, 0x00};
    std::memcpy(image + mineTickRva, mine, sizeof(mine));
    constexpr Byte electricity[]{0x48, 0x89, 0x5C, 0x24, 0x18, 0x48, 0x89, 0x6C,
                                 0x24, 0x20, 0x41, 0x56, 0x48, 0x83, 0xEC, 0x20};
    std::memcpy(image + mineElectricityRva, electricity, sizeof(electricity));
    call(mineElectricityCall, mineElectricityRva);
    call(mineCall, recipeRva);
    call(mineTickCall, mineTickRva);
    call(treatmentCall, treatmentRva);
    call(tickCall, recipeRva);
    call(shortfallCall, recipeRva);
    call(windowCall, windowRva);
    for (const auto site : rowCalls)
        call(site, rowRva);
    hooks = 0;
}
std::vector<Byte> calls() {
    std::vector<Byte> out(image + windowCall, image + windowCall + 5);
    for (const auto site : rowCalls)
        out.insert(out.end(), image + site, image + site + 5);
    return out;
}
TsmHost test_host() {
    DWORD old{};
    REQUIRE(VirtualProtect(image, sizeof(storage), PAGE_EXECUTE_READWRITE, &old));
    TsmHost host{};
    host.structSize = sizeof(host);
    host.exeBase = image;
    host.exeSize = 0xAE9000;
    host.log = quiet;
    host.readablePtr = [](const void*, size_t) { return 1; };
    host.installInlineHook = bind;
    host.allocNear = relays;
    return host;
}
template <class T> T get(const Building& b, std::size_t offset) {
    T value{};
    std::memcpy(&value, b.object.data() + offset, sizeof(value));
    return value;
}
// Output 3, history slots 1 to 10, the given next index.
void measured(Building& b, std::int32_t next) {
    Building::put(b.object, 0xDDC, 3.F);
    Building::put(b.object, 0xDE0, 7.F);
    Building::put(b.object, 0xDE4, 5.5F);
    Building::put(b.object, 0x1350, next);
    for (int i = 0; i < 10; ++i)
        Building::put(b.object, 0x1354 + 4 * i, static_cast<float>(i + 1));
}
mbf::production::Sources* mineSources{};
void native_mine(void*, void* building) {
    (void)tick_amount(*mineSources, building, 1, mineCall + 5);
}
// Put a call of a detour at a reviewed site, which gives it the verified return address.
template <class F> F stub(unsigned site, const void* detour) {
    constexpr Byte enter[]{0x48, 0x83, 0xEC, 0x28}, leave[]{0x48, 0x83, 0xC4, 0x28, 0xC3};
    std::memcpy(image + site - sizeof(enter), enter, sizeof(enter));
    const auto relative = static_cast<std::int32_t>(static_cast<const Byte*>(detour) - (image + site + 5));
    image[site] = 0xE8;
    std::memcpy(image + site + 1, &relative, sizeof(relative));
    std::memcpy(image + site + 5, leave, sizeof(leave));
    FlushInstructionCache(GetCurrentProcess(), image + site - sizeof(enter), 14);
    return reinterpret_cast<F>(image + site - sizeof(enter));
}
double fallbackAmount = 2, fallbackElectricity = 1.5;
const void* fallbackBuilding{};
int fallbacks{};
bool fallback(const void* building, const mbf::native::Identity&, uint32_t type, uint32_t subtype,
              mbf::grid::Production& out) noexcept {
    ++fallbacks;
    out = {fallbackAmount, fallbackElectricity};
    return building == fallbackBuilding &&
           (type == 6 || type == 7 || type == 0x11 || type == 0x61 || type == 0x62) && subtype == 2;
}
struct Fallbacks {
    explicit Fallbacks(Building& building) {
        fallbackAmount = 2;
        fallbackElectricity = 1.5;
        fallbacks = 0;
        fallbackBuilding = building.object.data();
        Building::put(building.definition, 0x368, std::uint32_t{6});
        Building::put(building.definition, 0x370, std::uint32_t{2});
        set_fallback(fallback);
    }
    ~Fallbacks() {
        set_fallback(nullptr);
    }
};
using RecipeStub = void* (*)(void*, void*, void*, float);
using ElectricityStub = void* (*)(void*, void*, void*);
RecipeStub mineRecipeStub{};
ElectricityStub mineElectricityStub{};
Result* mineResult{};
void native_mine_calls(void*, void* building) {
    mineRecipeStub(nullptr, mineResult->object.data(), building, 1);
    mineElectricityStub(nullptr, building, mineResult->object.data());
}
} // namespace

TEST_CASE("A consumer source has priority over the framework value") {
    mbf::production::Sources sources;
    REQUIRE(sources.add("plant", source) == MBF_OK);
    Building plant("plant"), other("other");
    const Fallbacks scope(other);
    accepted = plant.object.data();
    factor = 3;
    shownOutput = 1.5;
    float ratio = 0;
    CHECK(tick_amount(sources, accepted, 1, tickCall + 5, &ratio) == 3);
    CHECK(ratio == 1);
    CHECK(fallbacks == 0);
    // A failed source keeps the native values. The framework does not replace them.
    accepted = nullptr;
    CHECK(tick_amount(sources, plant.object.data(), 1, tickCall + 5, &ratio) == 1);
    CHECK(fallbacks == 0);
    CHECK(tick_amount(sources, other.object.data(), 1, tickCall + 5, &ratio) == 2);
    CHECK(ratio == .75F);
    CHECK(fallbacks == 1);
}

TEST_CASE("Framework values give the electricity correction of each caller") {
    mbf::production::Sources sources;
    Building plant("plant");
    const Fallbacks scope(plant);
    const void* object = plant.object.data();
    float ratio = 0;
    CHECK(tick_amount(sources, object, 3, tickCall + 5, &ratio) == 6);
    CHECK(ratio == .75F);
    CHECK(tick_amount(sources, object, 1, shortfallCall + 5, &ratio) == 2);
    CHECK(ratio == .75F);
    CHECK(tick_amount(sources, object, 3, treatmentCall + 5, &ratio) == 6);
    CHECK(ratio == .75F);
    CHECK(tick_amount(sources, object, 3, mineCall + 5, &ratio) == 6);
    CHECK(ratio == 1);
    fallbackAmount = 0;
    CHECK(tick_amount(sources, object, 3, tickCall + 5, &ratio) == 0);
    CHECK(ratio == 1);
    // Zero is a value. It also scales the electricity output row of the window.
    fallbackElectricity = 0;
    CHECK(shown_list(sources, object, plant.list(0x8C8), plant.output[0].resource)->first->amount == 0);
    fallbackElectricity = 1.5;
    for (const double bad :
         {-1., 1e300, std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()}) {
        for (const bool electricity : {false, true}) {
            fallbackAmount = electricity ? 2 : bad;
            fallbackElectricity = electricity ? bad : 1.5;
            CHECK(tick_amount(sources, object, 3, tickCall + 5, &ratio) == 3);
            CHECK(ratio == 1);
        }
    }
}

TEST_CASE("Only electricity inputs of a well formed result change") {
    auto result = recipe_result(2);
    scale_electricity(result.object.data(), &power, .75F);
    CHECK(result.entries[0].amount == -15);
    CHECK(result.entries[1].amount == -10);
    CHECK(result.entries[2].amount == 6);

    auto* first = result.entries.data();
    const auto unchanged = [&] {
        scale_electricity(result.object.data(), &power, .5F);
        CHECK(result.entries[0].amount == -15);
    };
    result.bind(first, reinterpret_cast<Entry*>(reinterpret_cast<Byte*>(first + 1) + 4));
    unchanged();
    result.bind(first + 1, first);
    unchanged();
    result.bind(nullptr, first);
    unchanged();
    result.bind(first, first + 65);
    unchanged();
    result.bind(first, first + 3);
    for (const float ratio : {-1.F, std::numeric_limits<float>::infinity()}) {
        scale_electricity(result.object.data(), &power, ratio);
        CHECK(result.entries[0].amount == -15);
    }
    scale_electricity(result.object.data(), nullptr, .5F);
    scale_electricity(nullptr, &power, .5F);
    CHECK(result.entries[0].amount == -15);
}

TEST_CASE("The recipe and mine electricity detours scale framework electricity") {
    const auto host = test_host();
    fixture();
    REQUIRE((install(host) & (MBF_PRODUCTION_SCALING | MBF_PRODUCTION_MINES | MBF_PRODUCTION_TREATMENT)) ==
            (MBF_PRODUCTION_SCALING | MBF_PRODUCTION_MINES | MBF_PRODUCTION_TREATMENT));
    const void* resource = &power;
    std::memcpy(image + worldRva + electricityOffset, &resource, sizeof(resource));
    Building plant("plant"), other("plant");
    const Fallbacks scope(plant);
    Result result;
    recipeTarget = &result;
    const auto recipe = [&](RecipeStub run, Building& building) {
        run(nullptr, result.object.data(), building.object.data(), 1);
    };
    const auto tickStub = stub<RecipeStub>(tickCall, recipeDetour);
    recipe(tickStub, plant);
    CHECK(result.entries[0].amount == -15);
    CHECK(result.entries[1].amount == -10);
    CHECK(result.entries[2].amount == 6);
    recipe(stub<RecipeStub>(shortfallCall, recipeDetour), plant);
    CHECK(result.entries[0].amount == -15);
    recipe(stub<RecipeStub>(treatmentCall, treatmentDetour), plant);
    CHECK(result.entries[0].amount == -15);
    recipe(tickStub, other);
    CHECK(result.entries[0].amount == -10);

    mineRecipeStub = stub<RecipeStub>(mineCall, recipeDetour);
    mineElectricityStub = stub<ElectricityStub>(mineElectricityCall, electricityDetour);
    mineResult = &result;
    minePrevious = native_mine_calls;
    fixture();
    REQUIRE((install(host) & MBF_PRODUCTION_MINES));
    std::memcpy(image + worldRva + electricityOffset, &resource, sizeof(resource));
    mineRecipeStub = stub<RecipeStub>(mineCall, recipeDetour);
    mineElectricityStub = stub<ElectricityStub>(mineElectricityCall, electricityDetour);
    const auto tickMine = reinterpret_cast<void (*)(void*, void*)>(mineDetour);
    measured(plant, 1);
    tickMine(nullptr, plant.object.data());
    CHECK(result.entries[0].amount == -12);
    CHECK(result.entries[1].amount == -10);
    CHECK(result.entries[2].amount == 6);
    tickMine(nullptr, other.object.data());
    CHECK(result.entries[0].amount == -8);
    // Without all mine bindings each mine detour keeps the native result.
    fixture();
    image[mineTickRva] = 0x90;
    REQUIRE_FALSE((install(host) & MBF_PRODUCTION_MINES));
    std::memcpy(image + worldRva + electricityOffset, &resource, sizeof(resource));
    mineRecipeStub = stub<RecipeStub>(mineCall, recipeDetour);
    mineElectricityStub = stub<ElectricityStub>(mineElectricityCall, electricityDetour);
    native_mine_calls(nullptr, plant.object.data());
    CHECK(result.entries[0].amount == -8);
    CHECK(result.entries[1].amount == -5);
    minePrevious = nullptr;
}

TEST_CASE("The window shows the framework electricity in its input row") {
    mbf::production::Sources sources;
    // The first window query seals the registry.
    REQUIRE(sources.add("sourced", source) == MBF_OK);
    Building plant("plant");
    const Fallbacks scope(plant);
    const void* object = plant.object.data();
    const void* electricity = plant.input[0].resource;
    const auto* input = shown_list(sources, object, plant.list(0x898), electricity);
    CHECK(input->first[0].amount == 8.4F * 1.5F);
    CHECK(input->first[1].amount == 2);
    const auto* output = shown_list(sources, object, plant.list(0x8C8), plant.output[0].resource);
    CHECK(output->first->amount == 21000);
    CHECK(shown_list(sources, object, plant.list(0x898))->first[0].amount == 8.4F * 2);
    fallbackAmount = 0;
    fallbackElectricity = 1;
    for (auto type : {6U, 0x61U, 0x62U, 0x11U, 7U}) {
        Building::put(plant.definition, 0x368, type);
        const auto* stopped = shown_list(sources, object, plant.list(0x898), electricity);
        CHECK(stopped->first[0].amount == (type == 7 ? 8.4F : 0.F));
        CHECK(stopped->first[1].amount == 0);
        CHECK(shown_list(sources, object, plant.list(0x8C8), plant.output[0].resource)->first->amount == 0);
    }
    // A consumer source keeps its input factor for electricity.
    Building sourced("sourced");
    accepted = sourced.object.data();
    factor = 2;
    shownOutput = 1.5;
    const auto* own = shown_list(sources, accepted, sourced.list(0x898), sourced.input[0].resource);
    CHECK(own->first[0].amount == 4.2F);
}

TEST_CASE("One factor for both recipe calls of one accepted tick") {
    mbf::production::Sources sources;
    REQUIRE(sources.add("plant", source) == MBF_OK);
    Building plant("plant"), other("factory");
    accepted = plant.object.data();
    factor = 2;
    shownOutput = 1.5;
    queries = 0;
    CHECK(tick_amount(sources, accepted, 3, tickCall + 5) == 6);
    factor = 9;
    CHECK(tick_amount(sources, accepted, 1, shortfallCall + 5) == 2);
    CHECK(queries == 1);
    CHECK(tick_amount(sources, accepted, 1, shortfallCall + 5) == 1);
    CHECK(tick_amount(sources, accepted, 3, 0x7D7890) == 3);
    CHECK(tick_amount(sources, other.object.data(), 3, tickCall + 5) == 3);
    CHECK(tick_amount(sources, nullptr, 3, tickCall + 5) == 3);
    factor = -1;
    CHECK(tick_amount(sources, accepted, 3, tickCall + 5) == 3);
    CHECK(tick_amount(sources, accepted, 3, shortfallCall + 5) == 3);
}

TEST_CASE("Mine and treatment callers scale once for the accepted building only") {
    mbf::production::Sources sources;
    REQUIRE(sources.add("plant", source) == MBF_OK);
    Building plant("plant"), other("plant");
    accepted = plant.object.data();
    for (const auto caller : {mineCall + 5, treatmentCall + 5}) {
        factor = 2;
        queries = 0;
        CHECK(tick_amount(sources, accepted, 3, caller) == 6);
        CHECK(queries == 1);
        CHECK(tick_amount(sources, other.object.data(), 3, caller) == 3);
        factor = -1;
        CHECK(tick_amount(sources, accepted, 3, caller) == 3);
    }
    factor = 2;
    CHECK(tick_amount(sources, accepted, 3, tickCall + 5) == 6);
    queries = 0;
    CHECK(tick_amount(sources, accepted, 3, 0x7D7890) == 3);
    CHECK(queries == 0);
    CHECK(tick_amount(sources, accepted, 1, shortfallCall + 5) == 2);
}

TEST_CASE("Mine output correction changes the output, the last history slot and the average") {
    Building mine("mine");
    void* object = mine.object.data();
    measured(mine, 0);
    correct_output(object, 2);
    CHECK(get<float>(mine, 0xDDC) == 6);
    CHECK(get<float>(mine, 0x1354 + 36) == 20);
    CHECK(get<float>(mine, 0x1354) == 1);
    CHECK(get<float>(mine, 0xDE4) == 6.5F);
    CHECK(get<float>(mine, 0xDE0) == 7);
    CHECK(get<std::int32_t>(mine, 0x1350) == 0);
    measured(mine, 4);
    correct_output(object, 2);
    CHECK(get<float>(mine, 0x1354 + 12) == 8);
    CHECK(get<float>(mine, 0xDE4) == 5.9F);
    for (const auto next : {-1, 10}) {
        measured(mine, next);
        const auto before = mine.object;
        correct_output(object, 2);
        CHECK(mine.object == before);
    }
    for (const auto bad : {std::numeric_limits<float>::infinity(), std::numeric_limits<float>::max()}) {
        measured(mine, 0);
        const auto before = mine.object;
        correct_output(object, bad);
        CHECK(mine.object == before);
    }
    correct_output(nullptr, 2);
}

TEST_CASE("The mine detour corrects only a scaled tick of this building") {
    mbf::production::Sources sources;
    REQUIRE(sources.add("mine", source) == MBF_OK);
    mineSources = &sources;
    minePrevious = native_mine;
    const auto host = test_host();
    fixture();
    REQUIRE((install(host) & MBF_PRODUCTION_MINES));
    const auto detour = reinterpret_cast<void (*)(void*, void*)>(mineDetour);
    Building mine("mine");
    accepted = mine.object.data();
    factor = 2;
    measured(mine, 1);
    detour(nullptr, mine.object.data());
    CHECK(get<float>(mine, 0xDDC) == 6);
    CHECK(get<float>(mine, 0x1354) == 2);
    accepted = nullptr;
    measured(mine, 1);
    const auto before = mine.object;
    detour(nullptr, mine.object.data());
    CHECK(mine.object == before);
    minePrevious = nullptr;
}

TEST_CASE("Window lists are scaled copies of the definition lists") {
    mbf::production::Sources sources;
    REQUIRE(sources.add("plant", source) == MBF_OK);
    Building plant("plant"), other("plant");
    accepted = plant.object.data();
    factor = 2;
    shownOutput = 1.5;
    const auto* output = shown_list(sources, accepted, plant.list(0x8C8));
    REQUIRE(output != plant.list(0x8C8));
    CHECK(output->last - output->first == 1);
    CHECK(output->first->amount == 15750);
    CHECK(output->first->resource == &plant.output);
    CHECK(output->first->extra == 5);
    const auto* input = shown_list(sources, accepted, plant.list(0x898));
    CHECK(input->first->amount == 4.2F);
    CHECK(plant.output[0].amount == 10500);
    CHECK(plant.input[0].amount == 8.4F);
    // Another building, another list and a failed query keep the original.
    CHECK(shown_list(sources, other.object.data(), other.list(0x8C8)) == other.list(0x8C8));
    CHECK(shown_list(sources, accepted, other.list(0x8C8)) == other.list(0x8C8));
    CHECK(shown_list(sources, nullptr, plant.list(0x8C8)) == plant.list(0x8C8));
    shownOutput = -1;
    CHECK(shown_list(sources, accepted, plant.list(0x8C8)) == plant.list(0x8C8));
    // Catch2 runs the tests in random order.
    shownOutput = 1.5;
}

TEST_CASE("Each feature installs independently. The window needs all five calls") {
    auto host = test_host();
    constexpr uint32_t scaling = MBF_PRODUCTION_SCALING, shown = MBF_PRODUCTION_SHOWN,
                       treatment = MBF_PRODUCTION_TREATMENT, mines = MBF_PRODUCTION_MINES;

    fixture();
    for (const auto site : {windowCall, rowCalls[0], rowCalls[1], rowCalls[2], rowCalls[3]}) {
        fixture();
        image[site] = 0x90;
        const auto before = calls();
        CHECK(install(host) == (scaling | treatment | mines));
        CHECK(calls() == before);
    }
    for (const auto site : {tickCall, shortfallCall}) {
        fixture();
        call(site, recipeRva + 16);
        CHECK(install(host) == (shown | treatment | mines));
        CHECK(hooks == 4);
    }
    for (const auto site : {mineCall, mineTickCall, mineElectricityCall}) {
        fixture();
        call(site, recipeRva + 16);
        CHECK(install(host) == (scaling | shown | treatment));
        CHECK(hooks == 2);
    }
    fixture();
    image[mineTickRva] = 0x90;
    CHECK(install(host) == (scaling | shown | treatment));
    CHECK(hooks == 3);
    fixture();
    image[mineElectricityRva] = 0x90;
    CHECK(install(host) == (scaling | shown | treatment));
    CHECK(hooks == 2);
    fixture();
    call(treatmentCall, treatmentRva + 16);
    CHECK(install(host) == (scaling | shown | mines));
    CHECK(hooks == 3);
    fixture();
    image[treatmentRva] = 0x90;
    CHECK(install(host) == (scaling | shown | mines));
    CHECK(hooks == 3);
    // Factories and mines need the recipe hook. Treatment and the window do not.
    fixture();
    image[recipeRva] = 0x90;
    CHECK(install(host) == (shown | treatment));
    CHECK(hooks == 1);
    fixture();
    call(tickCall, recipeRva + 16);
    call(mineCall, recipeRva + 16);
    CHECK(install(host) == (shown | treatment));
    CHECK(hooks == 1);
    fixture();
    const auto original = calls();
    CHECK(install(host) == (scaling | shown | treatment | mines));
    CHECK(hooks == 4);
    CHECK(calls() != original);
    host.exeSize = 0x1000;
    CHECK(install(host) == 0);
}
