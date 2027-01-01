#pragma once
#include "install_recipe.hpp"
#include "inventory.hpp"
#include "recipe_effects.hpp"
#include "save_codec.hpp"
#include <array>
#include <limits>
#include <mbf/capacity.h>
#include <mbf/grid.h>
#include <memory>
#include <optional>
#include <span>

namespace mbf::grid {
// Internal type of a profile that takes the native type at its first use. Never saved.
inline constexpr uint32_t anyType = std::numeric_limits<uint32_t>::max();
// The game reports a type that differs from the type of the profile. One call for each asset.
using ReportType = void (*)(const char* asset, uint32_t profile, uint32_t game) noexcept;
void set_type_report(ReportType);
void update_providers(double date) noexcept;
// Exact name. The duplicate check of packages uses it. Other functions also serve a mirrored asset.
[[nodiscard]] bool has_profile(std::string_view asset);
// Startup only. An existing grid owns its categories. Contributions append distinct groups.
struct ExtensionBase {
    uint32_t type{};
    std::map<std::string, unsigned> categories;
    Names equipment;
};
[[nodiscard]] std::optional<ExtensionBase> extension_base(std::string_view asset);
// anyType if the asset has no profile or no type yet.
[[nodiscard]] uint32_t bound_type(std::string_view asset);
struct Site {
    std::string asset;
    float x{}, z{};
    auto operator<=>(const Site&) const = default;
};
bool has_initial_modules(std::string_view asset, uint32_t type);
void init_provider_site(const Site&, uint32_t type, std::string_view anchor);
using RequirementNotes = std::vector<std::wstring>;
struct Part {
    std::string id;
    std::wstring name, details;
    std::string pixels;
    bool available{};
    std::array<std::wstring, 2> cost{L"No cost supplied", L""}, effects{L"No effects supplied", L""};
    std::wstring dependency{L"Free slot"};
    std::string requiredCategory;
    std::wstring reason;
    std::vector<std::wstring> effectSummary;
    std::string packageWaste;
    std::string removalWaste;
    Recipe recipe;
    std::vector<std::wstring> requirements; // Materials and workdays for the cost table.
    RequirementNotes requirementNotes;      // Display text from the module profile.
    // A saved module that cannot be active. It has no effect and the player can only remove it.
    bool placeholder{};
    unsigned slots{1};
    bool fixedBill{};
};
// A read-only description of one module. Each building can supply a different bill and effects.
struct LibraryUse {
    std::wstring group;
    unsigned capacity{}, limit{};
    Part part;
};
struct LibraryModule {
    std::string category;
    std::wstring categoryName;
    std::wstring name;
    unsigned slots{};
    std::vector<std::wstring> conditions;
    std::map<std::string, LibraryUse> buildings;
    // Optional heading within one category, such as the network of a connection.
    std::wstring subgroup;
};
using Library = std::map<std::string, LibraryModule>;
// Read the definitions after startup. Do not bind a building type or create a site.
Library library();
Part unassigned_part(const std::string& id);
struct Cell {
    unsigned index{};
    InstanceId serial{};
    std::shared_ptr<const Part> installed;
    std::vector<Part> choices;
    // Name of an installed module that depends on this one. If it is set, the player cannot remove this one.
    std::wstring keep{};
};
struct Group {
    std::wstring name;
    std::vector<Cell> cells;
    std::string category;
};
enum class Block {
    none,
    waiting,
    unavailable,
    snapshot,
    file,
    building,
    timeout,
    recovery,
    format,
    interrupted
};
// One order in the queue of a building. Both order stores use it.
struct Queued {
    // The first cell of the order in this view. -1 if this view has no such cell.
    int slot = -1;
    unsigned slots = 1;
    std::wstring name;
    // 12 x 10 icon of the module. Empty if unknown.
    std::string pixels;
    uint64_t generation{};
    bool connection{}, queued{};
    // 1 is the head of the queue.
    unsigned place{};
    // Name of the module that a replacement order replaces. Empty for a usual order.
    std::wstring previous{};
    std::string module{};
    bool operator==(const Queued&) const = default;
};
struct View {
    Site site;
    uint64_t revision{};
    std::vector<Group> groups;
    bool blocked{}, pending{};
    Block reason{};
    bool connection{};
    std::vector<std::wstring> spotStatus;
    // All orders of the building, in queue order.
    std::vector<Queued> queue;
};
using ReadRecipe = std::string (*)(const char*);
void set_recipe_reader(ReadRecipe);
bool has_recipe_default(const char* id);
// Requests the materials of the recipe setting of a module before its profile is registered. Without a
// recipe reader, the registration does it later.
void request_setting(const std::string& id) noexcept;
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
    // Spot ID of a connection order. Empty for a normal module.
    std::string spot;
    // Position in the queue of the two order stores. A lower value is first.
    uint64_t rank{};
    // ID of the module that a replacement order replaces. Empty for a usual order.
    std::string replaces{};
    // Number of earlier grid rows in the save, including rows that failed to load.
    uint64_t savedEarlier{};
    // Keep the original target when the profile or the part cannot supply this slot.
    struct SavedSlot {
        std::string category;
        unsigned offset{}, width{};
        bool operator==(const SavedSlot&) const = default;
    };
    std::optional<SavedSlot> unavailable{};
    // Service uses the native order lifecycle but never occupies or replaces a slot.
    std::string service{};
    float serviceWear{};
    bool operator==(const Installation&) const = default;
};
struct ServiceRow {
    std::string category;
    std::wstring name;
    double wear{};
    Recipe cost;
    bool busy{}, ordered{};
    uint64_t cancel{};
};
using ServiceDays = unsigned (*)(const char*);
void set_service_days(ServiceDays);
std::vector<ServiceRow> maintenance(const Site&, uint32_t type, std::string_view anchor,
                                    std::optional<double> date = {});
bool order_service(const Site&, uint32_t type, std::string_view anchor, const ServiceRow&);
bool servicing(const Site&);
bool supports_profile(std::string_view);
bool service_due(float wear, bool enabled, float threshold);
// A started order is always first.
inline bool before(const Installation& a, const Installation& b) {
    const bool first = a.phase != InstallPhase::queued, second = b.phase != InstallPhase::queued;
    return first != second ? first : a.rank < b.rank;
}
// A new value is higher than all earlier values.
uint64_t next_rank();
void enable_installation(bool enabled, bool available = true);
// Runtime state, default false. If true, each change is free and immediate. Saved orders stay.
void set_free(bool);
// Extra cost of a native repair bill for the installed modules that follow its wear.
struct RepairCost {
    Recipe recipe;
    unsigned modules{};
};
// One ID follows one source only. MBF_DUPLICATE for another source or share.
uint32_t bind_wear(std::string_view id, double share, WearSource source = WearSource::building);
// Ratios to the native values for one building.
struct Production {
    double amount = 1, electricity = 1;
    std::shared_ptr<const mbf::RecipeEffects> recipe{};
    double waste = 1, air = 1;
};
// Registration of a package profile. `baseProduction` is from 0 to 1. A plugin profile has 1.
// `bills` can be null.
uint32_t configure_package(const MbfBuildingProfile* spec, const MbfGridPart* parts, uint32_t count,
                           const MbfInstallation* info, const MbfConstructionBill* bills,
                           double baseProduction, MbfCapacityQuery capacity = nullptr,
                           MbfEquipmentFit accepts = nullptr, MbfCostPermille costPermille = nullptr,
                           std::span<const RequirementNotes> notes = {},
                           const std::map<std::string, Names>& extensions = {}, bool extend = false,
                           std::span<const MbfReplacementBill> swaps = {}) noexcept;
// Empty keeps the native behaviour. Does not create a store.
// While the module data is blocked, a base other than 1 gives the base.
std::optional<Production> production(const Site&, uint32_t type, std::string_view anchor) noexcept;
// Value of a linked inventory. Null removes it.
void set_production(uint64_t handle, const Production*) noexcept;
// Empty when nothing applies. Does not create a store.
// Counts only the modules that are bound to 'source'.
RepairCost repair_cost(const Site&, uint32_t type, std::string_view anchor, double wear,
                       WearSource source = WearSource::building);
// The head of this store.
std::unique_ptr<Installation> installation(const Site&);
// The head of each building, with 'true' if the building waits for its consumer.
std::vector<std::pair<Installation, bool>> heads();
// All orders of this store.
std::vector<Installation> orders_of_all();
// The orders of both stores in queue order. The slot of a connection order is -1.
// The optional output gives the connection orders from the same read, in their original order.
std::vector<Queued> queue(const Site&, std::vector<Installation>* connectionOrders = nullptr);
std::size_t queue_size(const Site&);
// Removes a queued order of this store. Then it drops the orders that depend on it.
bool cancel(const Site&, uint64_t generation);
// Orders that could not stay in the queue. Each call empties the list.
std::vector<Installation> take_dropped();
// Sets the ranks of one building again after a load. Each value of 'earlier' is for one connection order:
// the number of grid orders in front of it. The result has the ranks of the connection orders.
std::vector<uint64_t> merge_ranks(const Site&, const std::vector<uint64_t>& earlier);
bool transition(const Installation&, InstallPhase);
bool abandon(const Installation&);
bool activate(const Installation&);
const MbfGridApi& service() noexcept;
std::shared_ptr<const View> view(const Site& site, uint32_t type, std::string_view anchor = {});
bool current(const View& view);
using Deposit = bool (*)(const Site&, uint32_t, std::string_view, const Part&) noexcept;
using PrepareRemoval = void (*)(Part&);
// True only if the game has no waste management.
using WasteOff = bool (*)() noexcept;
// 'check' validates the request without submitting waste to the game.
// 'wasteOff' lets a removal that cannot call 'callback' succeed.
void set_deposit(Deposit callback, PrepareRemoval prepare = nullptr, Deposit check = nullptr,
                 WasteOff wasteOff = nullptr);
// A replacement of a module that this profile does not have gives no waste.
bool deposit_bound(uint64_t handle, const std::string& id, bool replacement = false);
// The selected cell comes first. Further copies use the first free runs in the same category.
unsigned install_limit(const View&, unsigned index, const std::string& id);
bool change(const View& view, unsigned index, std::string_view install, unsigned count = 1);
// Submit the next immediate change only after a linked simulation confirms the previous one.
bool continue_installations();
// Replaces the installed module that covers this cell. The new module starts at the first cell of the old
// one.
bool replace(const View& view, unsigned index, std::string_view id);
// The properties are the conditions of the linked inventory. Each call replaces the stored copy.
uint32_t link(const Site& site, uint64_t handle, const Inventory& actual, const Properties& properties = {});
void ready();
void check_lifetime(const Site&);
void check_lifetimes();
bool sync(uint64_t handle, const Inventory& actual, const Properties& properties = {}) noexcept;
void set_properties(uint64_t handle, const Properties& properties) noexcept;
void unlink(uint64_t handle) noexcept;
using Anchors = std::map<Site, std::string>;
// Anchor and site of all other complete buildings. Their saved modules stay inactive.
using Others = std::map<std::string, Site>;
std::string capture(const Anchors& live, const Others& others = {},
                    const std::map<std::string, std::string>& saved = {},
                    save::GridImage* sections = nullptr);
// Returns the number of inventories without a verified building. Keep their source file intact.
size_t restore(std::string_view payload, const Anchors& live, const Others& others = {},
               const std::map<std::string, std::string>& remap = {},
               const std::set<std::string>& unmatched = {}, const save::GridImage* sections = nullptr);
void validate_sections(const save::GridImage& image);
void read_only();
inline constexpr size_t maximum_orders = 100'000;
constexpr bool room_for_orders(size_t used, size_t extra) {
    return used <= maximum_orders && extra <= maximum_orders - used;
}
// The owner list contains the namespaces of unregistered modules.
struct Inactive {
    size_t modules{}, buildings{}, orders{}, outside{}, missing{}, incompatible{}, droppedOrders{},
        reactivated{};
    bool historyInvalid{};
    std::string owners;
};
Inactive inactive();
// Also clears the connection orders.
void clear(Block reason = Block::none);
// False while the saved inventory waits or is blocked.
bool usable();
bool update_failed();
// Count queries have a site but no live anchor. Reject a retired instance.
void set_anchor_check(bool (*current)(std::string_view));
bool supports(std::string_view asset, uint32_t type);
} // namespace mbf::grid
