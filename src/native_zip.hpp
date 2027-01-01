#pragma once
#include <cstdint>
#include <tesmio_api.h>

namespace mbf::native {
inline constexpr unsigned zipLoadFlag = 0x9ddc77, zipLoadName = 0x9deca0;
[[nodiscard]] bool zip_load_binding(const TsmHost&) noexcept;
[[nodiscard]] bool install_zip_packer(const TsmHost&, void* (*callback)(), std::uintptr_t* previous) noexcept;
} // namespace mbf::native
