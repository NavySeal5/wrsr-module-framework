#pragma once
#include "inventory.hpp"
#include <mbf/providers.h>
#include <memory>

namespace mbf::providers {
const MbfProvidersApi& service() noexcept;
bool registered(std::string_view owner) noexcept;
bool valid(const BehaviourBinding&) noexcept;
bool enabled() noexcept;
// The site owns these values. Only successful deliveries can publish a live base.
struct DeliveryState {
    Properties bases;
    Names failed;
    Names delivered;
};
std::vector<std::wstring> preview(const Catalog& catalog, const Quantities& before, const Quantities& after,
                                  std::string_view asset, const DeliveryState* snapshot = nullptr) noexcept;

class Runtime {
    struct Data;
    std::unique_ptr<Data> data_;

  public:
    Runtime() noexcept;
    Runtime(Runtime&&) noexcept;
    Runtime& operator=(Runtime&&) noexcept;
    ~Runtime();
    [[nodiscard]] bool active() const noexcept;
    [[nodiscard]] bool bound() const noexcept;
    [[nodiscard]] const DeliveryState* delivery(uint64_t revision) const noexcept;
    void reset() noexcept;
    // Process teardown only. Other DLLs may already have destroyed their state.
    void abandon() noexcept;
    void update(const std::string& asset, float x, float z, const std::string& anchor, uint64_t revision,
                const SlotProfile&, const Catalog&, Inventory&, const Properties&, double date) noexcept;
};
} // namespace mbf::providers
