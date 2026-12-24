#pragma once
#include <array>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <windows.h>
namespace mbf::local {
namespace fs = std::filesystem;
inline std::string utf8(const fs::path& path) {
    const auto value = path.generic_u8string();
    return {value.begin(), value.end()};
}
// The Workshop item folders in the order of priority. The game folder contains the program.
inline std::array<fs::path, 2> item_roots() {
    wchar_t path[MAX_PATH]{};
    const auto n = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (!n || n >= MAX_PATH)
        throw std::runtime_error("Missing game path");
    const auto game = fs::path(path).parent_path();
    const auto steam = game.parent_path().parent_path();
    return {game / "media_soviet" / "workshop_wip", steam / "workshop" / "content" / "784150"};
}
inline fs::path local_path(const fs::path& raw) {
    auto path = fs::absolute(raw).lexically_normal();
    if (path.root_name().native().size() != 2 || path.root_name().native()[1] != L':')
        throw std::invalid_argument("Supply a local file on a drive");
    const auto drive = GetDriveTypeW(path.root_path().c_str());
    if (drive != DRIVE_FIXED && drive != DRIVE_REMOVABLE && drive != DRIVE_RAMDISK)
        throw std::invalid_argument("Supply a local file on a fixed, removable or RAM drive");
    auto current = path.root_path();
    for (const auto& part : path.relative_path()) {
        if (part.native().find(L':') != std::wstring::npos)
            throw std::invalid_argument("Alternate streams are not supported");
        current /= part;
        const auto attributes = GetFileAttributesW(current.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES)
            throw std::invalid_argument(utf8(current) + ": missing or inaccessible file");
        if (attributes & FILE_ATTRIBUTE_REPARSE_POINT)
            throw std::invalid_argument(utf8(current) + ": linked paths are not supported");
    }
    if (!fs::is_regular_file(path))
        throw std::invalid_argument(utf8(path) + ": expected a regular file");
    return path;
}
inline std::string read_input(const fs::path& file) {
    const auto size = fs::file_size(file);
    if (size > std::uintmax_t{4} * 1024 * 1024)
        throw std::invalid_argument(utf8(file) + ": file exceeds 4 MiB");
    std::ifstream input(file, std::ios::binary);
    std::string bytes(static_cast<std::size_t>(size), '\0');
    if (!input.read(bytes.data(), static_cast<std::streamsize>(size)) ||
        input.peek() != std::char_traits<char>::eof())
        throw std::invalid_argument(utf8(file) + ": cannot read the complete file");
    return bytes;
}
} // namespace mbf::local
