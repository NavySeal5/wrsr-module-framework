#pragma once

#include "save_codec.hpp"
#include <filesystem>
#include <functional>

namespace mbf::save {
struct Participant {
    std::uint32_t version;
    std::function<bool(std::string_view)> validate;
    // Supply both callbacks to allow verified recovery on load. Writes remain strict.
    std::function<std::size_t(std::string_view)> required_size{};
    std::function<bool(std::string_view)> accept_damaged{};
};

// Keys are registered file stems. They never come from the save data.
using Participants = std::map<std::string, Participant, std::less<>>;
[[nodiscard]] Files load_files(const std::filesystem::path& directory, const Snapshot& expected,
                               const Participants& participants);

// One serialized writer per slot. Begin before native save. If the result is uncertain,
// leave the marker in place. Never use destruction as proof of a successful save.
class Transaction {
  public:
    Transaction(const std::filesystem::path& directory, std::string slot, std::string generation,
                Participants participants);
    Transaction(const Transaction&) = delete;
    Transaction& operator=(const Transaction&) = delete;
    void native_unchanged();
    void native_saved(std::string native, Files payloads);
    void replace_next();
    void finish();

  private:
    enum class State { waiting, staged, closed };
    void check_marker() const;
    void check_file(const std::string& owner, bool temporary) const;

    std::filesystem::path directory_;
    Snapshot snapshot_;
    Participants participants_;
    std::string marker_;
    Files payloads_;
    Files::const_iterator next_;
    State state_ = State::waiting;
};
} // namespace mbf::save
