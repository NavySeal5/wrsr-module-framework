#include "snapshot_files.hpp"
#include <bit>
#include <stdexcept>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <wincrypt.h>

namespace mbf::save {
namespace {
namespace fs = std::filesystem;
constexpr std::array originalFiles{L"header.bin", L"buildings.bin", L"buildings_game.bin", L"vehicles.bin"};

void check(bool valid) {
    if (!valid)
        throw std::runtime_error("Cannot verify native save files");
}

template <size_t N>
std::array<uint64_t, N> times(const fs::path& dir, const std::array<const wchar_t*, N>& names,
                              bool beforeOverwrite = false) {
    std::array<uint64_t, N> result{};
    for (size_t i = 0; i < N; ++i) {
        WIN32_FILE_ATTRIBUTE_DATA data{};
        if (!GetFileAttributesExW((dir / names[i]).c_str(), GetFileExInfoStandard, &data)) {
            const auto code = GetLastError();
            check(code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND);
            continue;
        }
        check(!(data.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)));
        // A truncated file in a different autosave must not block a healthy slot.
        // The four original files are mandatory when we fingerprint the target.
        if constexpr (N == originalFiles.size()) {
            if (!data.nFileSizeHigh && !data.nFileSizeLow)
                continue;
        } else if (!beforeOverwrite)
            check(data.nFileSizeHigh || data.nFileSizeLow);
        result[i] = std::bit_cast<uint64_t>(data.ftLastWriteTime);
        check(result[i] != 0);
    }
    return result;
}

std::string hash_file(const fs::path& path) {
    const auto file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                  FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    check(file != INVALID_HANDLE_VALUE);
    BY_HANDLE_FILE_INFORMATION info{};
    const auto valid = GetFileInformationByHandle(file, &info) &&
                       !(info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) &&
                       !info.nFileSizeHigh && info.nFileSizeLow;
    const auto mapping = valid ? CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr) : nullptr;
    CloseHandle(file);
    check(mapping != nullptr);
    const auto* data =
        static_cast<const BYTE*>(MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, info.nFileSizeLow));
    CloseHandle(mapping);
    check(data != nullptr);
    BYTE hash[32]{};
    DWORD length = sizeof(hash);
    const auto ok = CryptHashCertificate2(L"SHA256", 0, nullptr, data, info.nFileSizeLow, hash, &length);
    UnmapViewOfFile(data);
    check(ok && length == sizeof(hash));
    constexpr char hex[] = "0123456789abcdef";
    std::string digest;
    for (auto b : hash) {
        digest += hex[b >> 4];
        digest += hex[b & 15];
    }
    return digest;
}

// A copy can have a different timestamp precision. A rename on the same volume
// keeps its directory identity. Do not rely on the path text to tell the two apart.
std::string directory_key(const fs::path& dir) {
    const auto handle = CreateFileW(
        dir.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    check(handle != INVALID_HANDLE_VALUE);
    BY_HANDLE_FILE_INFORMATION info{};
    const auto ok = GetFileInformationByHandle(handle, &info);
    CloseHandle(handle);
    check(ok && (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
          !(info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT));
    return std::to_string(info.dwVolumeSerialNumber) + "-" + std::to_string(info.nFileIndexHigh) + "-" +
           std::to_string(info.nFileIndexLow);
}
} // namespace

SlotTimes stamps(const fs::path& dir) {
    return times(dir, originalFiles);
}
AdditionalTimes additional_times(const fs::path& dir, bool beforeOverwrite) {
    return times(dir, additionalFiles, beforeOverwrite);
}

Snapshot fingerprint(const fs::path& dir) {
    const auto before = stamps(dir);
    std::string digest, stamp;
    for (size_t i = 0; i < originalFiles.size(); ++i) {
        check(before[i] != 0);
        stamp += std::to_string(before[i]) + "-";
        digest += hash_file(dir / originalFiles[i]);
    }
    check(stamps(dir) == before);
    return {dir.filename().string(), digest, stamp};
}

bool complete_write(const AdditionalTimes& before, const AdditionalTimes& after) {
    for (size_t i = 0; i < after.size(); ++i) {
        if (i < requiredAdditional && !after[i])
            return false;
        if ((before[i] || after[i]) && (!after[i] || before[i] == after[i]))
            return false;
    }
    return true;
}

Snapshot additional_evidence(const fs::path& dir, const std::string& baseTimes) {
    const auto before = additional_times(dir);
    const auto key = directory_key(dir);
    std::string digest, stamp = baseTimes;
    for (size_t i = 0; i < additionalFiles.size(); ++i) {
        check(i >= requiredAdditional || before[i]);
        stamp += std::to_string(before[i]) + "-";
        if (before[i])
            digest += hash_file(dir / additionalFiles[i]);
        else
            digest += "-";
        digest += "/";
    }
    check(additional_times(dir) == before && key == directory_key(dir));
    return {key, digest, stamp};
}
} // namespace mbf::save
