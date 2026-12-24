#include "save_transaction.hpp"
#include <cstdlib>
#include <exception>
#include <iostream>
#include <stdexcept>

namespace {
namespace fs = std::filesystem;
using namespace mbf::save;
const Snapshot previous{"synthetic", "unchanged", "first"};
const Snapshot current{"synthetic", "unchanged", "second"};
const Participants participants{
    {"ExampleClient", {1, [](std::string_view value) { return value.starts_with("client-"); }}},
    {"ModularFramework", {1, [](std::string_view value) { return value.starts_with("modules-"); }}}};

Files payloads(const Snapshot& snapshot) {
    return {{"ExampleClient", "client-" + snapshot.generation},
            {"ModularFramework", "modules-" + snapshot.generation}};
}

void interrupt(const fs::path& directory, int steps) {
    if (!fs::create_directories(directory)) {
        throw std::runtime_error("Restart fixture must use a new directory");
    }
    Transaction seed(directory, previous.slot, previous.generation, participants);
    seed.native_saved(previous.native, payloads(previous));
    seed.replace_next();
    seed.replace_next();
    seed.finish();

    Transaction write(directory, current.slot, current.generation, participants);
    write.native_saved(current.native, payloads(current));
    if (steps >= 1) {
        write.replace_next();
    }
    if (steps >= 2) {
        write.replace_next();
    }
    if (steps == 3) {
        write.finish();
    }
    // Exit only this test process. Skip stack unwinding to test recovery in a fresh process.
    std::_Exit(73);
}

bool rejected(const fs::path& directory, const Snapshot& snapshot) {
    try {
        static_cast<void>(load_files(directory, snapshot, participants));
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc != 4) {
            return 2;
        }
        const std::string run(argv[2]);
        const std::string step(argv[3]);
        if (run.size() != 16 || run.find_first_not_of("0123456789abcdef") != std::string::npos ||
            step.size() != 1 || step[0] < '0' || step[0] > '3') {
            return 2;
        }
        const auto dir = fs::path(MBF_FIXTURE_ROOT) / "restart-fixtures" / (run + "-" + step);
        if (std::string_view(argv[1]) == "write") {
            interrupt(dir, step[0] - '0');
        }
        if (std::string_view(argv[1]) != "check" || !rejected(dir, previous)) {
            return 3;
        }
        const bool ok = step == "3" ? load_files(dir, current, participants) == payloads(current)
                                    : rejected(dir, current);
        return ok ? 0 : 4;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
