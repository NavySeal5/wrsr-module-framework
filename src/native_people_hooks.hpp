#pragma once
#include "native_effects.hpp"
#include <cstdint>
#include <optional>
namespace mbf::native {
// Call only after native_section has checked the executable hash.
void start_people(const TsmHost&) noexcept;
namespace people {
enum class Kind : unsigned { worker, educated, residence, service, passenger };
constexpr queries::Mask request(Kind kind) noexcept {
    switch (kind) {
    case Kind::worker:
        return queries::workers;
    case Kind::educated:
        return queries::educated;
    case Kind::residence:
        return queries::residents;
    case Kind::service:
        return queries::services;
    case Kind::passenger:
        return queries::passengers;
    }
    return 0;
}
int staff_design(const Identity&, Kind) noexcept;
struct StaffLimits {
    int workers, educated;
};
StaffLimits staff_limits(const void* building, int workers, int educated) noexcept;
int project_staff(int selected, int design, int maximum) noexcept;
// Return address in the supported image, relative to its base.
std::optional<Kind> caption_role(std::uintptr_t return_rva, bool worker, bool educated) noexcept;
int limit(const SiteEffects&, Kind, int original, int maximum, int staff) noexcept;
// The game divides each role's actual contribution by its original selection.
double mixed_places(int workers, int specialists, int ordinary, int educated, int places) noexcept;
float quality(const SiteEffects&, float original) noexcept;
} // namespace people
} // namespace mbf::native
