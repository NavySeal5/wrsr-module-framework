#pragma once
#include <algorithm>
#include <array>
#include <filesystem>
#include <mbf/save.h>
#include <mutex>
#include <string>
#include <string_view>

namespace mbf::native {
uint32_t building_id(uint32_t index, uint64_t* out) noexcept;
}

namespace mbf::events {
// Registration ends before the first game save. The loader keeps all consumers loaded.
class SaveEvents {
    struct Subscriber {
        MbfSaved fn{};
        bool asciiOnly{};
    };
    std::array<Subscriber, 32> callbacks{};
    uint64_t serial{};

  public:
    bool has_subscribers() const noexcept {
        return callbacks.front().fn != nullptr;
    }
    uint32_t subscribe(MbfSaved fn, bool asciiOnly = false) noexcept {
        if (!fn)
            return MBF_INVALID;
        if (std::ranges::find(callbacks, fn, &Subscriber::fn) != callbacks.end())
            return MBF_DUPLICATE;
        const auto free = std::ranges::find(callbacks, nullptr, &Subscriber::fn);
        if (free == callbacks.end())
            return MBF_NO_SPACE;
        *free = {fn, asciiOnly};
        return MBF_OK;
    }
    // Encode the resolved Windows folder name once. Never send a lossy alias to a subscriber.
    bool saved(const std::filesystem::path& folder) {
        const auto bytes = folder.u8string();
        const std::string slot(bytes.begin(), bytes.end());
        if (slot.empty() || slot.back() == '.' || slot.back() == ' ' ||
            slot.find_first_of("/\\:<>\"|?*") != std::string::npos ||
            std::ranges::any_of(slot, [](unsigned char ch) { return ch < 32 || ch == 127; }))
            return false;
        const bool ascii = std::ranges::all_of(slot, [](unsigned char ch) { return ch < 128; });
        bool complete = true;
        const auto id = ++serial;
        for (auto [fn, asciiOnly] : callbacks) {
            if (!fn)
                break;
            if (asciiOnly && !ascii) {
                complete = false;
                continue;
            }
            try {
                fn(id, slot.c_str());
            } catch (...) {
                // A failed consumer must not prevent the next notification.
                complete = false;
            }
        }
        return complete;
    }
};
inline SaveEvents inventory;
inline std::mutex statusGuard;
inline MbfSaveSnapshot status{sizeof(MbfSaveSnapshot), MBF_SAVE_UNAVAILABLE, {}};
inline void update(uint32_t state, std::string_view id = {}) noexcept {
    std::lock_guard lock(statusGuard);
    status = {sizeof(MbfSaveSnapshot), state, {}};
    if (state == MBF_SAVE_VERIFIED) {
        if (id.size() == 32)
            std::ranges::copy(id, status.id);
        else
            status.status = MBF_SAVE_REJECTED;
    }
}
inline uint32_t snapshot(MbfSaveSnapshot* out) noexcept {
    if (!out || out->structSize < sizeof(MbfSaveSnapshot))
        return MBF_INVALID;
    std::lock_guard lock(statusGuard);
    *out = status;
    return MBF_OK;
}
inline const MbfSaveIdentityApi api{
    {sizeof(MbfSaveIdentityApi), MBF_SAVE_VERSION, [](MbfSaved fn) { return inventory.subscribe(fn); }},
    MBF_SAVE_IDENTITY_VERSION,
    snapshot,
    native::building_id};
inline const MbfSaveIdentityApi asciiApi{{sizeof(MbfSaveIdentityApi), MBF_SAVE_ASCII_VERSION,
                                          [](MbfSaved fn) { return inventory.subscribe(fn, true); }},
                                         MBF_SAVE_IDENTITY_VERSION,
                                         snapshot,
                                         native::building_id};
} // namespace mbf::events
