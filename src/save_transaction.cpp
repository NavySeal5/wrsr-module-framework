#include "save_transaction.hpp"
#include "save_file_io.hpp"
#include <set>
#include <stdexcept>
#include <system_error>
#include <utility>
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace mbf::save {
namespace {
namespace fs = std::filesystem;
constexpr auto pending = L"ModularFramework.pending";

void require(bool valid, const char* message) {
    if (!valid) {
        throw std::invalid_argument(message);
    }
}

[[noreturn]] void io_error(const char* operation) {
    const auto code = GetLastError();
    throw std::system_error(static_cast<int>(code), std::system_category(), operation);
}

struct File {
    explicit File(const fs::path& path, bool write)
        : value(CreateFileW(path.c_str(), write ? GENERIC_WRITE : GENERIC_READ, write ? 0 : FILE_SHARE_READ,
                            nullptr, write ? CREATE_NEW : OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT,
                            nullptr)) {
        if (value == INVALID_HANDLE_VALUE) {
            io_error(write ? "Create companion" : "Open companion");
        }
    }
    File(const File&) = delete;
    File& operator=(const File&) = delete;
    ~File() {
        CloseHandle(value);
    }
    HANDLE value;
};

} // namespace
void write_new(const fs::path& path, std::string_view bytes) {
    File file(path, true);
    DWORD actual{};
    if (!WriteFile(file.value, bytes.data(), static_cast<DWORD>(bytes.size()), &actual, nullptr)) {
        io_error("Write companion");
    }
    require(actual == bytes.size(), "Short companion write");
    if (!FlushFileBuffers(file.value)) {
        io_error("Flush companion");
    }
}

std::string read_file(const fs::path& path) {
    File file(path, false);
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(file.value, &info)) {
        io_error("Read companion information");
    }
    require(!(info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)),
            "Invalid companion file type");
    require(info.nFileSizeHigh == 0 && info.nFileSizeLow <= maximum_bytes, "Companion too large");
    std::string bytes(info.nFileSizeLow, '\0');
    DWORD actual{};
    if (!ReadFile(file.value, bytes.data(), info.nFileSizeLow, &actual, nullptr)) {
        io_error("Read companion");
    }
    require(actual == info.nFileSizeLow, "Short companion read");
    return bytes;
}

namespace {
fs::path location(const fs::path& dir, const std::string& owner, bool temporary) {
    return dir / (owner + (temporary ? ".dat.tmp" : ".dat"));
}

void check_participants(const Participants& participants) {
    require(participants.contains("ModularFramework"), "Missing framework participant");
    std::set<std::string> stems;
    for (const auto& [owner, participant] : participants) {
        require(participant.version > 0 && participant.validate, "Missing companion validator or version");
        require(static_cast<bool>(participant.required_size) == static_cast<bool>(participant.accept_damaged),
                "Incomplete recovery policy");
        require(owner != "ModularFramework" || !participant.required_size,
                "Equipment must be fully protected");
        require(!owner.empty() && owner.size() <= 128, "Invalid companion name length");
        std::string stem;
        for (const char c : owner) {
            const bool upper = c >= 'A' && c <= 'Z';
            require(upper || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-',
                    "Invalid companion name");
            stem += upper ? static_cast<char>(c - 'A' + 'a') : c;
        }
        const bool numbered_device = stem.size() == 4 &&
                                     (stem.starts_with("com") || stem.starts_with("lpt")) &&
                                     stem.back() >= '0' && stem.back() <= '9';
        require(!numbered_device && stem != "aux" && stem != "prn" && stem != "con" && stem != "nul",
                "Reserved companion name");
        require(stems.insert(stem).second, "Duplicate companion name");
    }
}

std::string checked_payload(const fs::path& path, const Snapshot& expected, const std::string& owner,
                            const Participant& participant, bool loading = false) {
    const auto bytes = read_file(path);
    auto result = participant.required_size ? decode_segmented(bytes) : Segmented{decode(bytes), 0, false};
    auto& record = result.record;
    require(record.snapshot == expected && record.owner == owner && record.version == participant.version,
            "Companion identity mismatch");
    if (participant.required_size) {
        require(participant.required_size(record.payload) == result.required, "Incorrect required prefix");
    }
    if (result.damaged) {
        require(loading && participant.accept_damaged && participant.accept_damaged(record.payload),
                "Invalid optional payload");
    } else {
        require(participant.validate(record.payload), "Invalid companion payload");
    }
    return std::move(record.payload);
}

void clear_marker(const fs::path& dir) {
    if (!DeleteFileW((dir / pending).c_str())) {
        io_error("Remove pending marker");
    }
}

void ensure_complete(const fs::path& dir) {
    if (GetFileAttributesW((dir / pending).c_str()) != INVALID_FILE_ATTRIBUTES) {
        throw std::invalid_argument("Incomplete companion transaction");
    }
    if (GetLastError() != ERROR_FILE_NOT_FOUND) {
        io_error("Check pending marker");
    }
}
} // namespace

Files load_files(const fs::path& directory, const Snapshot& expected, const Participants& participants) {
    check_participants(participants);
    ensure_complete(directory);
    Files result;
    for (const auto& [owner, participant] : participants) {
        result.emplace(
            owner, checked_payload(location(directory, owner, false), expected, owner, participant, true));
    }
    ensure_complete(directory);
    return result;
}

Transaction::Transaction(const fs::path& directory, std::string slot, std::string generation,
                         Participants participants)
    : directory_(fs::absolute(directory)), snapshot_{std::move(slot), "pending", std::move(generation)},
      participants_(std::move(participants)), marker_(encode({snapshot_, "pending", 1, {}})) {
    check_participants(participants_);
    for (const auto& [owner, participant] : participants_) {
        require(!fs::exists(location(directory_, owner, true)), "Unresolved companion staging file");
    }
    write_new(directory_ / pending, marker_);
    check_marker();
}

void Transaction::check_marker() const {
    require(read_file(directory_ / pending) == marker_, "Changed pending marker");
}

void Transaction::native_unchanged() {
    require(state_ == State::waiting, "Native save already resolved");
    state_ = State::closed;
    check_marker();
    clear_marker(directory_);
}

void Transaction::check_file(const std::string& owner, bool temporary) const {
    const auto payload =
        checked_payload(location(directory_, owner, temporary), snapshot_, owner, participants_.at(owner));
    require(payload == payloads_.at(owner), "Companion payload changed");
}

void Transaction::native_saved(std::string native, Files payloads) {
    require(state_ == State::waiting, "Native save already resolved");
    state_ = State::closed;
    check_marker();
    require(payloads.size() == participants_.size(), "Incomplete companion data");
    snapshot_.native = std::move(native);
    payloads_ = std::move(payloads);
    for (const auto& [owner, participant] : participants_) {
        require(payloads_.contains(owner), "Missing companion data");
        const Record record{snapshot_, owner, participant.version, payloads_.at(owner)};
        const auto bytes = participant.required_size
                               ? encode_segmented(record, participant.required_size(record.payload))
                               : encode(record);
        write_new(location(directory_, owner, true), bytes);
        check_file(owner, true);
    }
    next_ = payloads_.cbegin();
    state_ = State::staged;
}

void Transaction::replace_next() {
    require(state_ == State::staged && next_ != payloads_.cend(), "No staged companion");
    state_ = State::closed;
    check_marker();
    const auto& owner = next_->first;
    check_file(owner, true);
    if (!MoveFileExW(location(directory_, owner, true).c_str(), location(directory_, owner, false).c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        io_error("Replace companion");
    }
    ++next_;
    state_ = State::staged;
}

void Transaction::finish() {
    require(state_ == State::staged && next_ == payloads_.cend(), "Incomplete companion replacement");
    state_ = State::closed;
    for (const auto& [owner, payload] : payloads_) {
        check_file(owner, false);
    }
    check_marker();
    clear_marker(directory_);
}
} // namespace mbf::save
