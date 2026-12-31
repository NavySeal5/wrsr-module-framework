#pragma once
#include <algorithm>
#include <cstring>

namespace mbf::native {
// Recognize only the original instructions or a Tesmio absolute jump.
// The installer must also verify the destination module and executable page.
struct Chain {
    size_t length{};
    bool redirected{};
};
template <size_t N> Chain inspect_chain(const unsigned char (&bytes)[N], const unsigned char (&original)[N]) {
    static_assert(N >= 14);
    if (std::memcmp(bytes, original, N) == 0)
        return {N, false};
    constexpr unsigned char jump[]{0xff, 0x25, 0, 0, 0, 0};
    if (std::memcmp(bytes, jump, sizeof(jump)) != 0)
        return {};
    size_t i = 14;
    while (i < N && bytes[i] == 0x90)
        ++i;
    return std::memcmp(bytes + i, original + i, N - i) == 0 ? Chain{14, true} : Chain{};
}
} // namespace mbf::native
