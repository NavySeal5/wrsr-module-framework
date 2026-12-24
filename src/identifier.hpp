#pragma once
#include <cstddef>
#include <string_view>

namespace mbf {
// Reject an unterminated or oversized ID without scanning beyond 128 bytes.
inline std::string_view identifier(const char* text) noexcept {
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

} // namespace mbf
