#include "equipment.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>

namespace {
// Reject an unterminated or oversized ID without scanning beyond 128 bytes.
std::string_view identifier(const char* text) noexcept {
    if (!text) {
        return {};
    }
    bool separator = false;
    for (std::size_t i = 0; i < 128; ++i) {
        const char c = text[i];
        if (c == '\0') {
            if (separator && text[i - 1] != ':') {
                return {text, i};
            }
            return {};
        }
        if (c == ':' && !separator && i != 0) {
            separator = true;
        } else if (!(c >= 'a' && c <= 'z') && !(c >= '0' && c <= '9') && c != '.' && c != '_' && c != '-') {
            return {};
        }
    }
    return {};
}

struct Entry {
    explicit Entry(std::string_view value) : category(value) {}
    std::string category;
    MbfEquipment record{};
};

// Each map node owns both strings. No entry moves or changes after registration.
auto& registry() {
    static std::map<std::string, Entry, std::less<>> entries;
    return entries;
}

std::uint32_t register_equipment(const MbfEquipment* equipment) noexcept {
    if (!equipment || equipment->structSize < sizeof(MbfEquipment) || equipment->slots == 0) {
        return MBF_INVALID;
    }
    const auto id = identifier(equipment->id);
    const auto category = identifier(equipment->category);
    if (id.empty() || category.empty()) {
        return MBF_INVALID;
    }
    try {
        auto [it, added] = registry().try_emplace(std::string(id), category);
        if (!added) {
            return MBF_DUPLICATE;
        }
        it->second.record = {sizeof(MbfEquipment), it->first.c_str(), it->second.category.c_str(),
                             equipment->slots};
        return MBF_OK;
    } catch (...) {
        return MBF_ERROR;
    }
}

const MbfEquipment* find_equipment(const char* text) noexcept {
    const auto id = identifier(text);
    if (id.empty()) {
        return nullptr;
    }
    try {
        const auto& entries = registry();
        const auto it = entries.find(id);
        return it == entries.end() ? nullptr : &it->second.record;
    } catch (...) {
        return nullptr;
    }
}
} // namespace

const MbfApi& mbf::equipment_service() noexcept {
    static constexpr MbfApi table{sizeof(MbfApi), MBF_API_VERSION, register_equipment, find_equipment};
    return table;
}
