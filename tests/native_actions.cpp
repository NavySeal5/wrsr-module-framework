// The order window functions with synthetic memory and mock native functions. No game code runs.
#include "native_section.hpp"
#include <catch2/catch_test_macros.hpp>
#include <cstdarg>
#include <cstring>
#include <string>
#include <tesmio_api.h>
#include <vector>
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace {
using B = unsigned char;
alignas(4096) B image[0xae9000];
B context[0x15000], window[0x700], building[0x1000];
std::string lines;
std::vector<std::string> calls;
bool activeJob{true};

template <class T> void put(B* at, size_t offset, const T& value) {
    std::memcpy(at + offset, &value, sizeof(value));
}
template <class T> T take(const B* at) {
    T value{};
    std::memcpy(&value, at, sizeof(value));
    return value;
}
void log_line(const char* format, ...) {
    char text[512]{};
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    lines += text;
    lines += '\n';
}
bool job(B*, B*) {
    return activeJob;
}
void* open(B* ctx, int two, B* b, int z1, int z2, int flags, int z3, const wchar_t* text, B* w) {
    CHECK(ctx == context);
    CHECK(two == 2);
    CHECK(b == building);
    CHECK(z1 == 0);
    CHECK(z2 == 0);
    CHECK(flags == 0x21);
    CHECK(z3 == 0);
    CHECK(text == nullptr);
    CHECK(w == window);
    calls.emplace_back("open");
    return nullptr;
}
void play(B*, const char* name, bool one) {
    CHECK(one);
    calls.emplace_back(name);
}
const wchar_t* label(void* language, int id) {
    CHECK(language == image + 0x9e15a0);
    static std::wstring text;
    text = L"#" + std::to_wstring(id);
    return text.c_str();
}
template <class Fn> void jump(size_t at, Fn target) {
    const B code[]{0xff, 0x25, 0, 0, 0, 0};
    std::memcpy(image + at, code, sizeof(code));
    put(image, at + 6, target);
}
void emit(size_t at, std::initializer_list<B> bytes) {
    std::memcpy(image + at, bytes.begin(), bytes.size());
}
// The vanilla bytes at each call site that the binding check reads.
void sites() {
    emit(0x7b28d7, {0x48, 0x8b, 0xd6, 0xe8, 0x61, 0x01, 0xa1, 0xff, 0x44, 0x0f, 0xb6, 0xf0});
    emit(0x7b2bbe, {0xe8, 0x9d, 0x02, 0xc7, 0xff, 0x4c, 0x89, 0x7c, 0x24, 0x40, 0x4c, 0x89, 0x74,
                    0x24, 0x38, 0x44, 0x89, 0x74, 0x24, 0x30, 0xc7, 0x44, 0x24, 0x28, 0x21, 0x00,
                    0x00, 0x00, 0x44, 0x89, 0x74, 0x24, 0x20, 0x45, 0x33, 0xc9, 0x4c, 0x8b, 0xc6,
                    0x41, 0x8d, 0x51, 0x02, 0x48, 0x8b, 0xcf, 0xe8, 0xff, 0x16, 0xf7, 0xff});
}
const wchar_t* tooltip() {
    return reinterpret_cast<const wchar_t*>(context + 0xd640);
}
} // namespace

TEST_CASE("The order overlay opens the vanilla window through its gates") {
    DWORD old{};
    REQUIRE(VirtualProtect(image, sizeof(image), PAGE_EXECUTE_READWRITE, &old));
    TsmHost host{};
    host.exeBase = image;
    host.exeSize = sizeof(image);
    host.log = log_line;
    host.readablePtr = [](const void* p, size_t) { return p ? 1 : 0; };
    jump(0x1c2a40, &job);
    jump(0x7242f0, &open);
    jump(0x422e60, &play);
    put(image, 0x8b1930, &label);
    put(context, 0x5e4, 1);
    building[0xeb2] = 1;
    const auto can = [] { return mbf::native::can_open_order_window(context, window, building); };
    const auto show = [] {
        calls.clear();
        mbf::native::open_order_window(context, window, building);
    };

    // Changed call-site bytes disable the feature.
    sites();
    for (const size_t site : {0x7b28d7U, 0x7b2bbeU}) {
        image[site] ^= 1;
        lines.clear();
        mbf::native::start_order_actions(host);
        CHECK(lines.find("order overlay disabled") != std::string::npos);
        CHECK_FALSE(can());
        show();
        CHECK(calls.empty());
        mbf::native::order_window_tooltip(context);
        CHECK(std::wstring(tooltip()).empty());
        image[site] ^= 1;
    }
    lines.clear();
    mbf::native::start_order_actions(host);
    REQUIRE(lines.find("ModularFramework order overlay ready") != std::string::npos);

    // Each failed vanilla gate stops the call.
    const auto blocked = [&] {
        CHECK_FALSE(can());
        show();
        CHECK(calls.empty());
    };
    activeJob = false;
    blocked();
    activeJob = true;
    put(context, 0x5e4, 0);
    blocked();
    put(context, 0x5e4, 1);
    put(window, 0x248, 1);
    blocked();
    put(window, 0x248, 0);
    building[0xeb2] = 0;
    blocked();
    building[0xeb2] = 1;
    CHECK_FALSE(mbf::native::can_open_order_window(context, window, nullptr));

    // The sound comes first. The mock checks the arguments of the open call.
    CHECK(can());
    show();
    CHECK(calls == std::vector<std::string>{"gui_click", "open"});
    mbf::native::order_window_tooltip(context);
    CHECK(std::wstring(tooltip()) == L"#4162");
}
