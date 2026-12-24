#include "save_probe.h"
#include "building_identity.hpp"
#include "inventory_restore.hpp"
#include "inventory_service.hpp"
#include "save_transaction.hpp"
#include <cstdlib>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>

namespace {
using namespace mbf::save;
namespace fs = std::filesystem;
const BuildingIdentity plant{"0/0", "plant", 10, "west-plant", 7};

std::shared_ptr<mbf::EquipmentLayout> layout_for_probe() {
    auto layout = std::make_shared<mbf::EquipmentLayout>();
    if (!layout->slots.define("client", "client:boiler", {1}) ||
        !layout->catalog.add({sizeof(MbfEquipment), "client:heater", "client:boiler", 1})) {
        throw std::invalid_argument("Invalid fixture");
    }
    layout->wear = std::make_shared<mbf::WearPlan>(
        layout->catalog, mbf::WearRules{{"client:heater", {mbf::WearSource::native}}});
    auto& info = layout->details["client:heater"];
    info.installation = {{{"steel", 3}}, 8, 4};
    info.removal = {{}, 2, 1};
    info.recoverable = {{"steel", 2}};
    return layout;
}
const mbf::WorkPolicy replacement{true, false, true};

BuildingState equipment(std::string_view generation) {
    mbf::Inventory items(
        {{5, "client:heater", "client:boiler", 1, "Heater", 0.75, std::string(generation), "on"}}, 8);
    mbf::EquipmentPanel panel(1, 8, layout_for_probe(), items);
    if (mbf::WearBinding::advance(panel, panel.key(), {0, .75}) != 0) {
        throw std::invalid_argument("Unexpected initial wear");
    }
    const auto quote =
        panel.preview({panel.key(), mbf::ChangeKind::replace, "client:boiler", 5, "client:heater"});
    using mbf::Construction;
    if (!Construction::plan(panel, quote, replacement).allowed() ||
        !Construction::deliver(panel, panel.key(), {{"steel", 3}}, 5).allowed() ||
        !Construction::approve(panel, panel.key()).allowed() ||
        !Construction::advance(panel, panel.key(), 2).allowed() ||
        !Construction::advance(panel, panel.key(), 3).allowed()) {
        throw std::invalid_argument("Cannot stage work in test");
    }
    return {
        {{"west", plant}}, {{"west", items}}, {{"west", panel.work().value()}}, {{"west", *panel.order()}}};
}
bool verify_equipment(std::string_view bytes, std::string_view generation) {
    const auto decoded = decode_buildings(bytes);
    const auto matches = match_buildings(decoded.identities, {{499, plant}});
    return matches == Matches{{"west", 499}} && encode_buildings(equipment(generation)) == bytes;
}
} // namespace

// step -1 loads. Steps 0, 1 and 2 terminate the disposable test host. Step 3 commits.
extern "C" __declspec(dllexport) int mbfSaveProbe(const char* run, const char* owner, const char* generation,
                                                  const char* payload, uint64_t size, int step,
                                                  ProbePrefix prefix, ProbeValidate validate) noexcept {
    try {
        if (!run || !owner || !generation || !prefix || !validate || step < -1 || step > 3 ||
            size > maximum_bytes || (step >= 0 && (!payload || !size)) || (step < 0 && (payload || size))) {
            return 2;
        }
        const std::string name(run);
        if (name.size() != 16 || name.find_first_not_of("0123456789abcdef") != std::string::npos ||
            std::string_view(owner) == "ModularFramework") {
            return 2;
        }
        const auto directory = fs::current_path() / "paired-fixtures" / name;
        const Snapshot expected{"synthetic", "paused", generation};
        const Participants parties{
            {"ModularFramework",
             {1, [&](std::string_view data) { return verify_equipment(data, generation); }}},
            {owner,
             {1, [&](std::string_view data) { return validate(data.data(), data.size(), 0) == 1; },
              [&](std::string_view data) { return prefix(data.data(), data.size()); },
              [&](std::string_view data) { return validate(data.data(), data.size(), 1) == 1; }}}};
        if (step < 0) {
            const auto files = load_files(directory, expected, parties);
            if (files.size() != 2 || !files.contains(owner)) {
                return 3;
            }
            const auto& equipment_bytes = files.at("ModularFramework");
            const LiveBuildings buildings{{499, plant}};
            const auto layout = layout_for_probe();
            mbf::InventoryRestore restore(1, 2, decode_buildings(equipment_bytes), buildings,
                                          {{499, {layout, {}, replacement}}});
            const auto handles = restore.commit();
            const auto snapshot = mbf::capture_inventories(2, {{"west", plant}}, buildings);
            if (encode_buildings(snapshot) != equipment_bytes) {
                return 5;
            }
            auto* panel = mbf::bound_panel(handles->at("west"));
            if (!panel || !panel->work() || panel->work()->serial != 5 ||
                !panel->view().groups.at(0).items.at(0).operation.allowed()) {
                return 6;
            }
            if (panel->wear().size() != 1 || mbf::WearBinding::advance(*panel, panel->key(), {1, 1}) != 0 ||
                !panel->order() || panel->work()->fraction != .375 ||
                panel->inventory().records().at(0).condition != .75 ||
                !mbf::Construction::advance(*panel, panel->key(), 5).allowed()) {
                return 4;
            }
            const auto result = mbf::Construction::activate(*panel, panel->key());
            if (!result.result.allowed() || result.result.serial != 9 ||
                result.waste != mbf::Properties{{"steel", 2}} ||
                panel->inventory().records().at(0).condition != 1 || panel->work()) {
                return 8;
            }
            if (mbf::WearBinding::advance(*panel, panel->key(), {1, .98}) != 1 ||
                panel->inventory().records().at(0).condition != .98) {
                return 9;
            }
            return mbf::inventory_service().close(handles->at("west")) == MBF_OK ? 0 : 7;
        }
        if (!fs::create_directories(directory)) {
            return 2;
        }
        Transaction transaction(directory, expected.slot, generation, parties);
        transaction.native_saved(expected.native,
                                 {{"ModularFramework", encode_buildings(equipment(generation))},
                                  {owner, std::string(payload, size)}});
        if (step >= 1) {
            transaction.replace_next();
        }
        if (step >= 2) {
            transaction.replace_next();
        }
        if (step != 3) {
            std::_Exit(73);
        }
        transaction.finish();
        return 0;
    } catch (const std::invalid_argument&) {
        return 10;
    } catch (const std::system_error& error) {
        return error.code() == std::errc::no_such_file_or_directory ? 11 : 12;
    } catch (...) {
        return 13;
    }
}
