#include "grid.hpp"
#include "native_hook.hpp"
#include "waste_bins.hpp"
#include <charconv>
#include <cwchar>
#include <set>
#include <string>
#include <tesmio_api.h>

namespace mbf::native {
using namespace waste;
uintptr_t removal_building(const grid::Site&, uint32_t, std::string_view);
using Byte = unsigned char;
using CopyMixture = Address (*)(Address, Address);
using DepositWaste = void (*)(Address, Address, Address, float);
namespace {
bool parse_recipe(std::string_view recipe, Table& input) {
    if (recipe.size() >= 511)
        return false;
    for (auto& entry : input)
        entry.tonnes = 0;
    for (;;) {
        const auto comma = recipe.find(',');
        const auto item = recipe.substr(0, comma);
        const auto split = item.find(':');
        if (split == std::string_view::npos)
            return false;
        size_t index{};
        while (index < input.size() && item.substr(0, split) != names[index])
            ++index;
        if (index == input.size() || input[index].tonnes != 0)
            return false;
        auto& value = input[index].tonnes;
        const auto end = item.data() + item.size();
        const auto parsed = std::from_chars(item.data() + split + 1, end, value);
        if (parsed.ec != std::errc{} || parsed.ptr != end || !std::isnormal(value) || value <= 0)
            return false;
        if (comma == std::string_view::npos)
            break;
        recipe.remove_prefix(comma + 1);
    }
    return true;
}
constexpr char standard[] = "waste_other:0.100";
std::array<char, 512> defaultRecipe{};
bool has_config(const TsmHost& host) {
    return host.structSize >= offsetof(TsmHost, configString) + sizeof(host.configString) &&
           host.configString;
}
void read_recipe(const TsmHost& host, const char* key, const char* fallback, std::array<char, 512>& value) {
    std::memcpy(value.data(), fallback, std::strlen(fallback) + 1);
    if (has_config(host)) {
        host.configString("plugins\\ModularFramework.ini", "ModuleRemovalWaste", key, value.data(),
                          static_cast<int>(value.size()), fallback);
        value.back() = 0;
    }
}
const TsmHost* removalHost{};
constexpr unsigned copyRva = 0x21d0e0;
constexpr Byte copyEntry[]{0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec,
                           0x30, 0x48, 0x8b, 0xfa, 0x33, 0xc0, 0x48, 0x89, 0x01};
constexpr unsigned cleanupRva = 0x1b28ba;
constexpr Byte cleanupEntry[]{0x48, 0x8b, 0x0f, 0x48, 0x85, 0xc9, 0x74, 0x2d, 0x48, 0x8b,
                              0x57, 0x10, 0x48, 0x2b, 0xd1, 0x48, 0xc1, 0xfa, 0x04, 0x41,
                              0xb8, 0x10, 0,    0,    0,    0xe8, 0xb8, 0xf1, 0xe4, 0xff};

template <size_t N> bool callable(const TsmHost& host, unsigned rva, const Byte (&original)[N]) {
    Byte current[N]{};
    std::memcpy(current, host.exeBase + rva, N);
    const auto chain = inspect_chain(current, original);
    if (!chain.redirected)
        return chain.length != 0;
    // Call through the current entry so the waste probe and other verified hooks still run.
    void* target{};
    std::memcpy(&target, current + 6, sizeof(target));
    return check_chain_target(&host, target, rva, "removal waste");
}
} // namespace

bool add_removal(Address world, Address building, std::string_view recipe, CopyMixture copy,
                 DepositWaste deposit, bool commit) {
    Table input{};
    if (!building || !copy || !deposit || !reference_table(world, input) || !parse_recipe(recipe, input))
        return false;
    if (!commit)
        return true;

    // Follow 87CF5D and 87CF78. The game copies the recipe into its own storage.
    // The deposit consumes that copy even if it cannot find a bin.
    struct Mixture {
        Address first, last, limit;
    };
    const auto first = reinterpret_cast<Address>(input.data());
    const Mixture source{first, first + sizeof(input), first + sizeof(input)};
    Mixture owned{};
    const auto destination = reinterpret_cast<Address>(&owned);
    if (copy(destination, reinterpret_cast<Address>(&source)) != destination || !owned.first ||
        owned.first == first || owned.last - owned.first != sizeof(input) || owned.limit < owned.last)
        return false;
    // -1 tells the game that the masses are already in tonnes. There is no acceptance result.
    deposit(world, building, destination, -1.F);
    return true;
}
namespace {
void prepare_removal(grid::Part& part) {
    std::array<char, 512> value{};
    const char* fallback = part.packageWaste.empty() ? defaultRecipe.data() : part.packageWaste.c_str();
    read_recipe(*removalHost, part.id.c_str(), fallback, value);
    part.removalWaste = value.data();
    Table test{};
    if (!parse_recipe(part.removalWaste, test))
        removalHost->log(
            "ModularFramework invalid removal waste module=%s. Removal blocked when waste is on.",
            part.id.c_str());
}
enum class Mode { unknown, off, on };
Mode waste_mode() {
    int mode{};
    if (!removalHost || !removalHost->exeBase || removalHost->exeSize < worldRva + 0x12140 ||
        !copy_at(reinterpret_cast<Address>(removalHost->exeBase) + worldRva, 0x5e0, mode))
        return Mode::unknown;
    return mode > 0 ? Mode::on : Mode::off;
}
// A completed order tries again each service step. Log one denial for each module until a success.
std::set<std::string, std::less<>> denied;
bool dispose(const grid::Site& site, uint32_t type, std::string_view anchor, const grid::Part& part,
             bool commit) noexcept {
    const auto& host = *removalHost;
    const auto& id = part.id;
    const auto& text = part.removalWaste;
    try {
        const auto mode = waste_mode();
        if (mode == Mode::off) {
            if (commit)
                host.log("ModularFramework removal without waste module=%s management=off", id.c_str());
            return true;
        }
        if (mode == Mode::unknown) {
            host.log("ModularFramework removal denied. Cannot read waste management setting.");
            return false;
        }
        const auto world = reinterpret_cast<Address>(host.exeBase) + worldRva;
        if (callable(host, copyRva, copyEntry) && callable(host, depositRva, depositEntry) &&
            std::memcmp(host.exeBase + cleanupRva, cleanupEntry, sizeof(cleanupEntry)) == 0 &&
            add_removal(world, removal_building(site, type, anchor), text,
                        reinterpret_cast<CopyMixture>(host.exeBase + copyRva),
                        reinterpret_cast<DepositWaste>(host.exeBase + depositRva), commit)) {
            if (commit) {
                denied.erase(id);
                host.log("ModularFramework removal waste submitted module=%s tonnes=%s", id.c_str(),
                         text.c_str());
            }
            return true;
        }
    } catch (...) {
    }
    try {
        if (denied.insert(id).second)
            host.log("ModularFramework removal denied module=%s. Check waste recipe, building and binding.",
                     id.c_str());
    } catch (...) {
    }
    return false;
}
bool remove_module(const grid::Site& site, uint32_t type, std::string_view anchor,
                   const grid::Part& part) noexcept {
    return dispose(site, type, anchor, part, true);
}
bool check_module(const grid::Site& site, uint32_t type, std::string_view anchor,
                  const grid::Part& part) noexcept {
    return dispose(site, type, anchor, part, false);
}
} // namespace
void configure_removal(const TsmHost& host) noexcept {
    read_recipe(host, "Default", standard, defaultRecipe);
    Table test{};
    if (!parse_recipe(defaultRecipe.data(), test)) {
        host.log("ModularFramework invalid default removal waste. Using %s", standard);
        std::memcpy(defaultRecipe.data(), standard, sizeof(standard));
    }
    host.log("ModularFramework default removal waste=%s", defaultRecipe.data());
}
std::wstring removal_label(const grid::Part& part) {
    const auto mode = waste_mode();
    if (mode == Mode::off)
        return L"No waste. Management off.";
    if (mode == Mode::unknown)
        return L"Waste setting unavailable.";
    Table input{};
    if (!parse_recipe(part.removalWaste, input))
        return L"Invalid waste recipe.";
    double total{};
    for (const auto& item : input)
        total += item.tonnes;
    wchar_t label[64]{};
    std::swprintf(label, 64, L"Mixed waste  %.6g t", total);
    return label;
}
void start_removal(const TsmHost& host) {
    removalHost = &host;
    grid::set_deposit(remove_module, prepare_removal, check_module,
                      []() noexcept { return waste_mode() == Mode::off; });
}
} // namespace mbf::native
