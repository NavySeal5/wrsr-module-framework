#pragma once
#include "modifiers.hpp"
#include <mbf/effects.h>
#include <optional>
namespace mbf {
class EquipmentPanel;
class EquipmentPreview;
struct EffectInputs {
    Quantities active;
    Weights weights;
};
// Both values are ratios to the native values. Electricity does not include the amount.
struct ProductionFactors {
    double amount = 1, electricity = 1;
};
struct EffectRoute {
    std::unique_ptr<PropertyCache> cache;
    std::optional<double> base;
    uint64_t delivered = 0; // Panel revisions start at one.
    MbfApplyEffect consumer = nullptr, adapter = nullptr;
    bool claimed = false, conflict = false, failed = false;
    std::optional<double> lastValue;
};
const EquipmentPreview* pending_effects(uint64_t, uint64_t) noexcept;
void notify_effects(EquipmentPanel&) noexcept;
Names effect_properties(const Catalog&, std::string_view equipment);
void release_effects(EquipmentPanel&) noexcept;
const MbfEffectsApi& effect_service() noexcept;
// Receives the reason for each failed equipment load. The text expires at return.
using Diagnostic = void (*)(const char*) noexcept;
void set_diagnostic(Diagnostic) noexcept;
void validate_effects(const Catalog&);
std::optional<MbfEffectResult> provider_result(const Catalog& catalog, const std::string& id,
                                               const Quantities& active, uint64_t revision,
                                               std::optional<double> base);
// True if a plugin registered a property for this namespace.
[[nodiscard]] bool property_registered(std::string_view owner);
std::vector<Modifier> site_modifiers(const Catalog&);
std::span<const Modifier> registered_modifiers() noexcept;
struct Emissions {
    double waste = 1, air = 1;
};
Emissions factory_emissions(const Catalog&, const EffectInputs&);
// Empty if the catalog has no production modifier.
std::optional<ProductionFactors> production_factors(const Catalog&, const EffectInputs&, double base = 1);
// Give a linked inventory to the native production hooks.
void bind_production(uint64_t handle, const char* asset, uint32_t type) noexcept;
} // namespace mbf
