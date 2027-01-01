#pragma once
#include "save_slot.hpp"

namespace mbf::save {
inline constexpr std::array originalFiles{L"header.bin", L"buildings.bin", L"buildings_game.bin",
                                          L"vehicles.bin"};
// The first seven are part of the complete folder save observed on build 26953348.
// Include the six network files when present. Preserve this order in the snapshot.
inline constexpr std::array additionalFiles{
    L"heating.bin",     L"stats.ini",  L"toolvr.bin",     L"replace_history.bin",
    L"usedveh.bin",     L"toolco.bin", L"windows.bin",    L"electro_high.bin",
    L"electro_low.bin", L"pipe.bin",   L"waterpipes.bin", L"factoryconnection.bin",
    L"conveyor.bin"};
inline constexpr size_t requiredAdditional = 7;
using AdditionalTimes = std::array<uint64_t, additionalFiles.size()>;

[[nodiscard]] SlotTimes stamps(const std::filesystem::path& dir);
[[nodiscard]] AdditionalTimes additional_times(const std::filesystem::path& dir,
                                               bool beforeOverwrite = false);
[[nodiscard]] Snapshot fingerprint(const std::filesystem::path& dir);
[[nodiscard]] Snapshot additional_evidence(const std::filesystem::path& dir, const std::string& baseTimes);
[[nodiscard]] bool complete_write(const AdditionalTimes& before, const AdditionalTimes& after);
} // namespace mbf::save
