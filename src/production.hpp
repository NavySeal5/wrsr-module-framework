#pragma once
#include <array>
#include <atomic>
#include <mbf/production.h>
#include <mutex>
#include <string_view>

namespace mbf::production {
// Append only registry. Lookups need no lock.
class Sources {
  public:
    static constexpr std::size_t capacity = 64;
    [[nodiscard]] uint32_t add(const char* asset, MbfProductionQuery query) noexcept;
    // A mirrored asset without its own source uses the source of its base asset.
    [[nodiscard]] MbfProductionQuery find(const char* asset) const noexcept;
    [[nodiscard]] bool empty() const noexcept {
        return count_.load() == 0;
    }
    // Refuse later registrations.
    void seal() noexcept;
    // False keeps the native behaviour. Values are unchanged on failure.
    [[nodiscard]] bool query(const void* building, const char* asset, double x, double z, uint32_t purpose,
                             MbfProductionValues& values) noexcept;

  private:
    struct Source {
        std::array<char, 128> asset{};
        MbfProductionQuery query{};
    };
    [[nodiscard]] MbfProductionQuery exact(std::string_view asset) const noexcept;
    std::array<Source, capacity> sources_{};
    std::atomic<std::size_t> count_{};
    std::atomic<bool> sealed_{};
    std::mutex guard_;
};
// Install the native bindings. Return the feature bits.
using Installer = uint32_t (*)() noexcept;
[[nodiscard]] Sources& sources() noexcept;
void set_installer(Installer) noexcept;
// Install one time. A mod that needs production calls this.
void require() noexcept;
// True if the installed bindings cover this building type.
[[nodiscard]] bool supports(uint32_t type) noexcept;
[[nodiscard]] const MbfProductionApi& service() noexcept;
} // namespace mbf::production
