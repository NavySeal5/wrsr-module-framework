#pragma once
#include <algorithm>
#include <array>
#include <mbf/save.h>
#include <string>

namespace mbf::events {
// Registration ends before the first game save. The loader keeps all consumers loaded.
class SaveEvents {
    std::array<MbfSaved, 32> callbacks{};
    uint64_t serial{};

  public:
    uint32_t subscribe(MbfSaved fn) noexcept {
        if (!fn)
            return MBF_INVALID;
        if (std::ranges::find(callbacks, fn) != callbacks.end())
            return MBF_DUPLICATE;
        const auto free = std::ranges::find(callbacks, nullptr);
        if (free == callbacks.end())
            return MBF_NO_SPACE;
        *free = fn;
        return MBF_OK;
    }
    void saved(const std::string& slot) noexcept {
        if (slot.empty() || slot.back() == '.' || slot.back() == ' ' ||
            slot.find_first_of("/\\:<>\"|?*") != std::string::npos ||
            !std::ranges::all_of(slot, [](unsigned char ch) { return ch >= 32 && ch < 127; }))
            return;
        const auto id = ++serial;
        for (auto fn : callbacks) {
            if (!fn)
                break;
            try {
                fn(id, slot.c_str());
            } catch (...) {
                // A failed consumer must not prevent the next notification.
            }
        }
    }
};
inline SaveEvents inventory;
inline const MbfSaveApi api{sizeof(MbfSaveApi), MBF_SAVE_VERSION,
                            [](MbfSaved fn) { return inventory.subscribe(fn); }};
} // namespace mbf::events
