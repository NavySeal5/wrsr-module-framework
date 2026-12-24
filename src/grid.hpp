#pragma once
#include "install_recipe.hpp"
#include "inventory.hpp"
#include <array>
#include <limits>
#include <mbf/grid.h>
#include <memory>
#include <optional>

namespace mbf::grid {
// Internal type of a profile that takes the native type at its first use. Never saved.
inline constexpr uint32_t anyType = std::numeric_limits<uint32_t>::max();
// The game reports a type that differs from the type of the profile. One call for each asset.
using ReportType = void (*)(const char* asset, uint32_t profile, uint32_t game) noexcept;
void set_type_report(ReportType);
[[nodiscard]] bool has_profile(std::string_view asset);
// anyType if the asset has no profile or no type yet.
[[nodiscard]] uint32_t bound_type(std::string_view asset);
struct Site {
    std::string asset;
    float x{}, z{};
    auto operator<=>(const Site&) const = default;
};
struct Part {
    std::string id;
    std::wstring name, details;
    std::string pixels;
    bool available{};
    std::array<std::wstring, 2> cost{L"No cost supplied", L""}, effects{L"No effects supplied", L""};
    std::wstring dependency{L"Free slot"};
    std::string requiredCategory;
    std::wstring reason;
    std::string removalWaste;
    Recipe recipe;
    std::vector<std::wstring> requirements;
    // A saved module that cannot be active. It has no effect and the player can only remove it.
    bool placeholder{};
};
struct Cell {
    unsigned index{};
    InstanceId serial{};
    std::shared_ptr<const Part> installed;
    std::vector<Part> choices;
};
struct Group {
    std::wstring name;
    std::vector<Cell> cells;
};
enum class Block { none, waiting, unavailable, snapshot, file, building };
struct View {
    Site site;
    uint64_t revision{};
    std::vector<Group> groups;
    bool blocked{}, pending{};
    Block reason{};
    bool installing{}, queued{};
    std::wstring installingName;
    bool power{};
    std::vector<std::wstring> spotStatus;
};
using ReadRecipe = std::string (*)(const char*);
void set_recipe_reader(ReadRecipe);
enum class InstallPhase { queued, active, complete };
struct Installation {
    Site site;
    std::string anchor;
    unsigned slot;
    InstallPhase phase;
    uint64_t generation{};
    uint32_t type{};
    std::string module;
    Recipe recipe;
    bool operator==(const Installation&) const = default;
};
void enable_installation(bool enabled, bool available = true);
// Extra cost of a building reconstruction for the installed modules that follow building wear.
struct RepairCost {
    Recipe recipe;
    unsigned modules{};
};
uint32_t bind_wear(std::string_view id, double share);
// Ratios to the native values for one building.
struct Production {
    double amount = 1, electricity = 1;
};
// Empty keeps the native behaviour. Does not create a store.
std::optional<Production> production(const Site&, uint32_t type, std::string_view anchor) noexcept;
// Value of a linked inventory. Null removes it.
void set_production(uint64_t handle, const Production*) noexcept;
// Empty when nothing applies. Does not create a store.
RepairCost repair_cost(const Site&, uint32_t type, std::string_view anchor, double wear);
std::vector<Installation> installations();
std::unique_ptr<Installation> installation(const Site&);
bool transition(const Installation&, InstallPhase);
bool abandon(const Installation&);
bool activate(const Installation&);
const MbfGridApi& service() noexcept;
std::shared_ptr<const View> view(const Site& site, uint32_t type, std::string_view anchor = {});
bool current(const View& view);
using Deposit = bool (*)(const Site&, uint32_t, std::string_view, const Part&) noexcept;
using PrepareRemoval = void (*)(Part&);
void set_deposit(Deposit callback, PrepareRemoval prepare = nullptr);
bool deposit_bound(uint64_t handle, const std::string& id);
bool change(const View& view, unsigned index, std::string_view install);
// The properties are the conditions of the linked inventory. Each call replaces the stored copy.
void link(const Site& site, uint64_t handle, const Inventory& actual, const Properties& properties = {});
void sync(uint64_t handle, const Inventory& actual, const Properties& properties = {}) noexcept;
void set_properties(uint64_t handle, const Properties& properties) noexcept;
void unlink(uint64_t handle) noexcept;
using Anchors = std::map<Site, std::string>;
// Anchor and site of all other complete buildings. Their saved modules stay inactive.
using Others = std::map<std::string, Site>;
std::string capture(const Anchors& live, const Others& others = {});
void restore(std::string_view payload, const Anchors& live, const Others& others = {});
// Saved data that is not active. The owner list has the namespaces of unregistered modules.
struct Inactive {
    size_t modules{}, buildings{}, orders{};
    std::string owners;
};
Inactive inactive();
void clear(Block reason = Block::none);
bool supports(std::string_view asset, uint32_t type);
} // namespace mbf::grid
