#include "native_production.hpp"
#include "selectors.hpp"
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

extern "C" float probe_mine_workday(void*, float, float);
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
const char power[32] = "eletric", coal[32] = "coal";
// Electricity input, coal input and electricity output.
Result recipe_result(float amount) {
    return Result({{-10 * amount, 0, &power, {}}, {-5 * amount, 0, &coal, {}}, {3 * amount, 0, &power, {}}});
}
Result* recipeTarget{};
void* native_recipe(void*, void*, void*, float amount) {
    *recipeTarget = recipe_result(amount);
    return recipeTarget;
}
const char chemicals[32] = "chemicals", usage[32] = "usagewater", clean[32] = "water";
void* native_treatment(void* world, void* out, void* building, float amount) {
    if (!world)
        return native_recipe(world, out, building, amount);
    *recipeTarget = Result(
        {{-2.6F * amount, 0, usage, {}}, {-.05F * amount, 0, chemicals, {}}, {24.F * amount, 0, clean, {}}});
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
        *previous = reinterpret_cast<void*>(&native_treatment);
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
    constexpr Byte workday[]{0x0F, 0x28, 0xC6, 0xF3, 0x41, 0x0F, 0x59, 0xC1,
                             0xF3, 0x0F, 0x11, 0x86, 0xDC, 0x0D, 0x00, 0x00};
    std::memcpy(image + mineWorkday, workday, sizeof(workday));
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
float divisor{};
mbf::production::Sources* mineSources{};
void native_mine(void*, void* building) {
    (void)tick_amount(*mineSources, building, 1, mineCall + 5);
    divisor = probe_mine_workday(building, 4, .75F);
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
std::shared_ptr<const mbf::RecipeEffects> fallbackRecipe;
int fallbacks{};
bool fallback(const void* building, const mbf::native::Identity&, uint32_t type, uint32_t subtype,
              mbf::grid::Production& out) noexcept {
    ++fallbacks;
    out = {fallbackAmount, fallbackElectricity};
    out.recipe = fallbackRecipe;
    return building == fallbackBuilding &&
           (type == 6 || type == 7 || type == 0x11 || type == 0x46 || type == 0x61 || type == 0x62) &&
           subtype == 2;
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
        fallbackRecipe.reset();
        set_fallback(nullptr);
    }
};
TEST_CASE("Plant lists apply output rows to shared recipes and mines and preserve treatment quantities") {
    mbf::production::Sources sources;
    Building plant("plantrows");
    Fallbacks scoped(plant);
    auto recipe = std::make_shared<mbf::RecipeEffects>();
    recipe->ratios[0]["heat"] = 1.25;
    fallbackRecipe = recipe;
    const char name[32] = "heat";
    plant.output[0] = {name, 10, 0};
    for (auto type : {6U, 0x11U, 0x46U, 7U, 0x61U, 0x62U}) {
        Building::put(plant.definition, 0x368, type);
        const auto* shown = shown_list(sources, plant.object.data(), plant.list(0x8c8));
        REQUIRE(shown);
        CHECK(shown->first->amount == ((type == 0x61 || type == 0x62) ? 20.F : 25.F));
        CHECK(plant.output[0].amount == 10);
    }
}
using RecipeStub = void* (*)(void*, void*, void*, float);
using ElectricityStub = void* (*)(void*, void*, void*);
RecipeStub mineRecipeStub{};
ElectricityStub mineElectricityStub{};
Result* mineResult{};
const void* mineOutputResource{};
void native_mine_calls(void*, void* building) {
    mineRecipeStub(nullptr, mineResult->object.data(), building, 1);
    if (mineOutputResource)
        mineResult->entries[2].resource = mineOutputResource;
    mineElectricityStub(nullptr, building, mineResult->object.data());
    divisor = probe_mine_workday(building, 4, .75F);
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
    // A factory shortfall must never reuse a treatment or mine recipe.
    CHECK(tick_amount(sources, object, 1, shortfallCall + 5, &ratio) == 1);
    CHECK(ratio == 1);
    CHECK(tick_amount(sources, object, 3, mineCall + 5, &ratio) == 6);
    CHECK(ratio == 1);
    CHECK(tick_amount(sources, object, 1, shortfallCall + 5, &ratio) == 1);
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

TEST_CASE("A coal modifier scales the local coefficient once and leaves the history to the game") {
    const auto host = test_host();
    fixture();
    minePrevious = native_mine_calls;
    REQUIRE((install(host) & MBF_PRODUCTION_MINES) != 0);
    const void* resource = &power;
    std::memcpy(image + worldRva + electricityOffset, &resource, sizeof(resource));
    Building mine("coal_mine");
    const Fallbacks scope(mine);
    Building::put(mine.definition, 0x368, 7U);
    const char ore[32] = "rawcoal";
    mine.output[0] = {ore, 4.2F, 0};
    Result result;
    recipeTarget = mineResult = &result;
    mineRecipeStub = stub<RecipeStub>(mineCall, recipeDetour);
    mineElectricityStub = stub<ElectricityStub>(mineElectricityCall, electricityDetour);
    const auto run = reinterpret_cast<void (*)(void*, void*)>(mineDetour);
    auto recipe = std::make_shared<mbf::RecipeEffects>();
    recipe->ratios[0]["rawcoal"] = 1.5;
    fallbackRecipe = recipe;
    fallbackAmount = 1;
    fallbackElectricity = 1;
    const auto check = [&](float expected) {
        measured(mine, 0);
        run(nullptr, mine.object.data());
        CHECK(get<float>(mine, 0xDDC) == 3 * expected);
        CHECK(divisor == (expected == 0 ? 4 : 4 * expected));
        CHECK(get<float>(mine, 0x1354 + 36) == 10);
        CHECK(get<float>(mine, 0x1354) == 1);
        CHECK(get<float>(mine, 0xDE4) == 5.5F);
        CHECK(get<float>(mine, 0xDE0) == 7);
        CHECK(mine.output[0].amount == 4.2F);
    };
    check(1); // No matching output in the synthetic tick.
    mineOutputResource = ore;
    check(1.5F);
    CHECK(result.entries[2].amount == 4.5F);
    CHECK(result.entries[0].amount == -8);
    fallbackAmount = 2;
    check(3);
    CHECK(result.entries[2].amount == 9);
    fallbackAmount = 0;
    check(0);
    CHECK(result.entries[2].amount == 0);
    fallbackAmount = 1;
    fallbackRecipe.reset();
    check(1);
    CHECK(result.entries[2].amount == 3);
    mineOutputResource = nullptr;
    minePrevious = nullptr;
}

TEST_CASE("Treatment panels use the same chemical modifier as the simulation on split input lists") {
    const auto host = test_host();
    fixture();
    const auto installed = install(host);
    REQUIRE((installed & MBF_PRODUCTION_TREATMENT));
    REQUIRE((installed & MBF_PRODUCTION_SHOWN));
    const auto run = stub<RecipeStub>(treatmentCall, treatmentDetour);
    Building plant("treatment_test");
    const Fallbacks scope(plant);
    fallbackAmount = fallbackElectricity = 1;
    mbf::publish_selectors(
        {},
        {{"treatment_test", mbf::design_facts("treatment_test", "vanilla",
                                              "$TYPE_WATER_TREATMENT\n$CONSUMPTION usagewater "
                                              "2.6\n$CONSUMPTION chemicals 0.05\n$PRODUCTION water 24\n")}});
    auto recipe = std::make_shared<mbf::RecipeEffects>();
    recipe->ratios[1]["chemicals"] = .5;
    plant.input[0] = {usage, 2.6F, 0};
    plant.input[1] = {chemicals, .05F, 0};
    const Row water = plant.input[0], chemical = plant.input[1];
    const List liquid{&water, &water + 1, &water + 1}, filtered{&chemical, &chemical + 1, &chemical + 1};
    Result result;
    recipeTarget = &result;
    mbf::production::Sources sources;
    const auto* building = plant.object.data();
    for (auto type : {0x61U, 0x62U}) {
        Building::put(plant.definition, 0x368, type);
        for (bool enabled : {true, false}) {
            fallbackRecipe = enabled ? recipe : nullptr;
            const auto expected = enabled ? .025F : .05F;
            run(&plant, result.object.data(), plant.object.data(), 1);
            REQUIRE(result.entries.size() == 3);
            CHECK(result.entries[0].amount == -2.6F);
            CHECK(result.entries[1].amount == -expected);
            CHECK(result.entries[2].amount == 24);
            const auto* waterRows = shown_list(sources, building, &liquid, nullptr, PanelList::liquid);
            const auto* chemicalRows =
                shown_list(sources, building, &filtered, nullptr, PanelList::materials);
            const Row foreign{chemicals, 42.F, 0};
            const List rejected{&foreign, &foreign + 1, &foreign + 1};
            CHECK(shown_list(sources, building, &rejected, nullptr, PanelList::materials) == &rejected);
            CHECK(waterRows->first->amount == 2.6F);
            CHECK(chemicalRows->first->amount == expected);
            CHECK(shown_list(sources, building, &filtered) == &filtered);
            CHECK(chemical.amount == .05F);
            CHECK(plant.input[1].amount == .05F);
        }
    }
    fallbackRecipe = recipe;
    Building::put(plant.definition, 0x368, 6U);
    CHECK(shown_list(sources, building, &filtered, nullptr, PanelList::materials) == &filtered);
    mbf::publish_selectors({}, {});
}

TEST_CASE("Mine rows follow the power rewrite and treatment rows preserve water balance") {
    const auto host = test_host();
    fixture();
    minePrevious = native_mine_calls;
    const auto installed = install(host);
    REQUIRE((installed & MBF_PRODUCTION_MINES) != 0);
    REQUIRE((installed & MBF_PRODUCTION_TREATMENT) != 0);
    const void* resource = &power;
    std::memcpy(image + worldRva + electricityOffset, &resource, sizeof(resource));
    Building plant("specialrows");
    const Fallbacks scope(plant);
    mbf::publish_selectors(
        {}, {{"specialrows",
              mbf::design_facts(
                  "specialrows", "vanilla",
                  "$CONSUMPTION coal 1\n$CONSUMPTION usagewater 1\n$CONSUMPTION_PER_SECOND eletric 1\n")}});
    auto recipe = std::make_shared<mbf::RecipeEffects>();
    recipe->ratios[0]["eletric"] = 3.;
    recipe->ratios[1]["coal"] = .5;
    recipe->ratios[1]["usagewater"] = .25;
    recipe->ratios[2]["eletric"] = .5;
    fallbackRecipe = recipe;
    Result result;
    recipeTarget = mineResult = &result;
    mineRecipeStub = stub<RecipeStub>(mineCall, recipeDetour);
    mineElectricityStub = stub<ElectricityStub>(mineElectricityCall, electricityDetour);
    Building::put(plant.definition, 0x368, 7U);
    measured(plant, 1);
    reinterpret_cast<void (*)(void*, void*)>(mineDetour)(nullptr, plant.object.data());
    CHECK(result.entries[0].amount == -6);
    CHECK(result.entries[1].amount == -5);
    CHECK(result.entries[2].amount == 18);
    minePrevious = nullptr;
    const auto treatment = stub<RecipeStub>(treatmentCall, treatmentDetour);
    const char water[32] = "usagewater";
    plant.input[0] = {water, 8, 0};
    plant.input[1] = {coal, 8, 0};
    mbf::production::Sources sources;
    for (auto type : {0x61U, 0x62U}) {
        Building::put(plant.definition, 0x368, type);
        treatment(nullptr, result.object.data(), plant.object.data(), 1);
        CHECK(result.entries[0].amount == -7.5F);
        CHECK(result.entries[1].amount == -5);
        CHECK(result.entries[2].amount == 6);
        const auto* shown = shown_list(sources, plant.object.data(), plant.list(0x898));
        REQUIRE(shown);
        CHECK(shown->first[0].amount == 16);
        CHECK(shown->first[1].amount == 8);
    }
    mbf::publish_selectors({}, {});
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

TEST_CASE("An empty grid skips its fallback and keeps external production sources") {
    Building plant("plant");
    Fallbacks scoped(plant);
    set_fallback(fallback, []() noexcept { return false; });
    mbf::production::Sources empty, external;
    accepted = plant.object.data();
    CHECK(tick_amount(empty, accepted, 3, tickCall + 5) == 3);
    CHECK(tick_amount(empty, accepted, 1, shortfallCall + 5) == 1);
    CHECK(shown_list(empty, accepted, plant.list(0x8c8)) == plant.list(0x8c8));
    CHECK(fallbacks == 0);
    REQUIRE(external.add("plant", source) == MBF_OK);
    factor = 2;
    CHECK(tick_amount(external, accepted, 3, tickCall + 5) == 6);
    CHECK(fallbacks == 0);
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
    CHECK(divisor == 8);
    CHECK(get<float>(mine, 0x1354) == 1);
    CHECK(probe_mine_workday(mine.object.data(), 4, .75F) == 4);
    CHECK(get<float>(mine, 0xDDC) == 3);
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

TEST_CASE("Each feature installs independently. The window needs all standard and treatment calls") {
    auto host = test_host();
    constexpr uint32_t scaling = MBF_PRODUCTION_SCALING, shown = MBF_PRODUCTION_SHOWN,
                       treatment = MBF_PRODUCTION_TREATMENT, mines = MBF_PRODUCTION_MINES;

    fixture();
    std::vector<unsigned> sites{windowCall};
    sites.insert(sites.end(), std::begin(rowCalls), std::end(rowCalls));
    for (const auto site : sites) {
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
        CHECK(hooks == 5);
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
    image[mineWorkday] = 0x90;
    CHECK(install(host) == (scaling | shown | treatment));
    CHECK(hooks == 2);
    fixture();
    image[mineElectricityRva] = 0x90;
    CHECK(install(host) == (scaling | shown | treatment));
    CHECK(hooks == 2);
    fixture();
    call(treatmentCall, treatmentRva + 16);
    CHECK(install(host) == (scaling | shown | mines));
    CHECK(hooks == 4);
    fixture();
    image[treatmentRva] = 0x90;
    CHECK(install(host) == (scaling | shown | mines));
    CHECK(hooks == 4);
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
    CHECK(hooks == 5);
    CHECK(calls() != original);
    host.exeSize = 0x1000;
    CHECK(install(host) == 0);
}
