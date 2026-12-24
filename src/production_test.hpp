#pragma once
#include <cstdint>

namespace mbf {
// Developer test modules for native production. Return the number of configured assets.
// An asset that another mod configured is not changed.
[[nodiscard]] uint32_t configure_production_test() noexcept;
} // namespace mbf
