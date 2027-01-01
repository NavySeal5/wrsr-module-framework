include("${CMAKE_CURRENT_LIST_DIR}/ModularFrameworkApi.cmake")

add_library(mbf_core STATIC src/slot_validation.cpp src/equipment.cpp src/building_modules.cpp src/grid.cpp src/inventory_events.cpp src/install_recipe.cpp src/inventory.cpp src/profile_cache.cpp
            src/modifiers.cpp src/effects.cpp src/save_codec.cpp src/building_identity.cpp src/equipment_panel.cpp src/equipment_dialog.cpp src/inventory_service.cpp src/construction.cpp src/wear.cpp src/definitions.cpp src/packages.cpp src/production.cpp src/building_wear.cpp src/package_loader.cpp)
target_link_libraries(mbf_core PUBLIC ModularFramework::Api)
target_sources(mbf_core PRIVATE src/native_status.cpp src/effect_preview.cpp src/selectors.cpp src/resource_families.cpp src/providers.cpp src/site_effects.cpp src/native_utilities.cpp src/builtin_properties.cpp src/recipe_effects.cpp src/native_people.cpp src/native_storage.cpp)
target_sources(mbf_core PRIVATE src/transformer.cpp src/profiles.cpp src/connection_orders.cpp src/resource_requests.cpp
               src/building_scan.cpp)
target_include_directories(mbf_core PUBLIC src)
target_compile_features(mbf_core PUBLIC cxx_std_20)

find_package(miniz CONFIG REQUIRED)
if(NOT BUILD_INTEGRATION)
    configure_file("${miniz_DIR}/copyright" miniz-LICENSE.txt COPYONLY)
endif()
add_library(mbf_save_files STATIC src/save_transaction.cpp src/inventory_file.cpp src/snapshot_files.cpp src/zip_inventory.cpp)
target_link_libraries(mbf_save_files PUBLIC mbf_core ole32 crypt32 PRIVATE miniz::miniz advapi32)

add_executable(mbf_validate src/validate.cpp)
target_compile_definitions(mbf_validate PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(mbf_validate PRIVATE mbf_core)

if(BUILD_INTEGRATION)
    set(imgui_default "${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui")
    if(NOT EXISTS "${imgui_default}/imgui.cpp")
        set(imgui_default "${CMAKE_CURRENT_SOURCE_DIR}/../wrsr-vehicle-production-manager/third_party/imgui")
    endif()
    set(MBF_IMGUI_DIR "${imgui_default}" CACHE PATH "Dear ImGui 1.92.8 sources")
    add_library(mbf_imgui STATIC
        "${MBF_IMGUI_DIR}/imgui.cpp" "${MBF_IMGUI_DIR}/imgui_draw.cpp"
        "${MBF_IMGUI_DIR}/imgui_tables.cpp" "${MBF_IMGUI_DIR}/imgui_widgets.cpp"
        "${MBF_IMGUI_DIR}/backends/imgui_impl_dx11.cpp")
    target_include_directories(mbf_imgui SYSTEM PUBLIC "${MBF_IMGUI_DIR}")
    target_compile_definitions(mbf_imgui PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_link_libraries(mbf_imgui PUBLIC d3d11 dxgi d3dcompiler)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        "${MBF_IMGUI_DIR}/LICENSE.txt" "${miniz_DIR}/copyright")
    file(READ "${MBF_IMGUI_DIR}/LICENSE.txt" imgui_license)
    file(READ "${miniz_DIR}/copyright" miniz_license)
    file(GENERATE OUTPUT THIRD-PARTY-LICENSES.txt CONTENT
        "Dear ImGui\n==========\n\n${imgui_license}\n\nminiz\n=====\n\n${miniz_license}"
        NEWLINE_STYLE CRLF)
    add_library(mbf_loader OBJECT src/installer.cpp src/overlay.cpp src/spot_overlay.cpp src/plugin.cpp src/native_section.cpp src/native_inventory.cpp src/native_zip.cpp src/native_grid.cpp src/native_waste.cpp src/native_installation.cpp src/native_actions.cpp src/native_production.cpp src/mine_workday.asm src/native_wear.cpp)
    set(native_adapters staff_controls staff_roles staff_recipe housing
        service_staff service_capacity station_warning cargo_progress)
    foreach(adapter IN LISTS native_adapters)
        target_sources(mbf_loader PRIVATE src/${adapter}.cpp src/${adapter}.asm)
    endforeach()
    target_sources(mbf_loader PRIVATE src/native_effects.cpp src/native_power.cpp src/native_power.asm
        src/native_utilities_hooks.cpp src/native_utilities_registers.asm
        src/native_people_hooks.cpp src/native_people_hooks.asm src/waste_generation.asm src/native_storage_hooks.cpp src/native_storage_hooks.asm)
    set(vue_default "${CMAKE_CURRENT_SOURCE_DIR}/third_party/vanilla-ui-extender")
    if(NOT EXISTS "${vue_default}/vanilla_ui_extender_api.h")
        set(vue_default "${CMAKE_CURRENT_SOURCE_DIR}/../wrsr-vanilla-ui-extender/include")
    endif()
    set(VUE_SDK "${vue_default}" CACHE PATH "Vanilla UI Extender 1.21 or later headers")
    # Older build trees store the checkout root. Keep direct header paths valid.
    if(NOT EXISTS "${VUE_SDK}/vanilla_ui_extender_api.h" AND EXISTS "${VUE_SDK}/include/vanilla_ui_extender_api.h")
        set(VUE_SDK "${VUE_SDK}/include")
    endif()
    if(NOT EXISTS "${VUE_SDK}/vanilla_ui_extender_api.h")
        message(FATAL_ERROR "Set VUE_SDK to the Vanilla UI Extender header directory.")
    endif()
    target_sources(mbf_loader PRIVATE src/native_transformer.cpp src/library_window.cpp src/overlay_panel.cpp src/module_icons.cpp)
    target_include_directories(mbf_loader SYSTEM PUBLIC "${VUE_SDK}")
    target_include_directories(mbf_loader SYSTEM PRIVATE third_party/construction-resources)
    target_compile_definitions(mbf_loader PRIVATE MBF_PLUGIN_VERSION="${PROJECT_VERSION}")
    target_link_libraries(mbf_loader PUBLIC mbf_core mbf_save_files Tesmio::Api crypt32 mbf_imgui windowscodecs ole32)
    # The Release plugin must ignore diagnostic settings in an existing INI.
    # Standalone tests can still exercise the probes in every configuration.
    add_library(mbf_probes STATIC EXCLUDE_FROM_ALL src/native_construction.cpp src/native_waste_probe.cpp)
    target_link_libraries(mbf_probes PRIVATE Tesmio::Api)
    target_compile_definitions(mbf_loader PUBLIC "$<$<CONFIG:Debug>:MBF_DEVELOPER_PROBES>")
    target_sources(mbf_loader PRIVATE "$<$<CONFIG:Debug>:src/production_test.cpp>")
    target_link_libraries(mbf_loader PUBLIC "$<$<CONFIG:Debug>:mbf_probes>")
    add_library(ModularFramework MODULE)
    target_link_libraries(ModularFramework PRIVATE mbf_loader)
    configure_file(config/ModularFramework.ini ModularFramework.ini COPYONLY)
endif()

if(BUILD_TESTING)
    enable_language(C)
    add_project_test(mbf_api_test tests/api.cpp)
    target_sources(mbf_api_test PRIVATE tests/provider.c)
    target_compile_definitions(mbf_api_test PRIVATE MBF_CMAKE_PRODUCTION_VERSION=${MBF_PRODUCTION_VERSION}
                                                     MBF_CMAKE_WEAR_VERSION=${MBF_WEAR_VERSION}
                                                     MBF_CMAKE_WEAR_RULES_VERSION=${MBF_WEAR_RULES_VERSION}
                                                     MBF_CMAKE_PRODUCTION_EFFECTS_VERSION=${MBF_PRODUCTION_EFFECTS_VERSION})
    target_compile_features(mbf_api_test PRIVATE c_std_11)
    target_compile_definitions(mbf_api_test PRIVATE MBF_CMAKE_API_VERSION=${MBF_API_VERSION})
    target_compile_definitions(mbf_api_test PRIVATE MBF_CMAKE_SAVE_VERSION=${MBF_SAVE_VERSION}
                                                     MBF_CMAKE_SAVE_ASCII_VERSION=${MBF_SAVE_ASCII_VERSION})
    target_compile_definitions(mbf_api_test PRIVATE MBF_CMAKE_CAPACITY_COST_VERSION=${MBF_CAPACITY_COST_VERSION})
    target_link_libraries(mbf_api_test PRIVATE ModularFramework::Api)

    add_project_test(mbf_production_test tests/production.cpp)
    target_link_libraries(mbf_production_test PRIVATE mbf_core)

    add_project_test(mbf_production_effects_test tests/production_effects.cpp)
    target_sources(mbf_production_effects_test PRIVATE src/production_test.cpp)
    target_link_libraries(mbf_production_effects_test PRIVATE mbf_core)

    add_project_test(mbf_building_wear_test tests/building_wear.cpp)
    target_link_libraries(mbf_building_wear_test PRIVATE mbf_core)

    add_project_test(mbf_slots_test tests/slot_validation.cpp)
    add_project_test(mbf_transformer_test tests/transformer.cpp)
    target_compile_definitions(mbf_transformer_test PRIVATE MBF_BUILDING_EXAMPLES="${CMAKE_CURRENT_SOURCE_DIR}/examples/buildings")
    add_test(NAME mbf_validate_buildings COMMAND mbf_validate --building
        "${CMAKE_CURRENT_SOURCE_DIR}/examples/buildings/mbf_transformer/mbf.building.jsonc"
        "${CMAKE_CURRENT_SOURCE_DIR}/examples/buildings/mbf_fixed/mbf.building.jsonc"
        "${CMAKE_CURRENT_SOURCE_DIR}/examples/buildings/mbf_shared/mbf.building.jsonc"
        "${CMAKE_CURRENT_SOURCE_DIR}/examples/buildings/mbf_yard/mbf.building.jsonc"
        "${CMAKE_CURRENT_SOURCE_DIR}/examples/buildings/mbf_connections/mbf.building.jsonc"
        "${CMAKE_CURRENT_SOURCE_DIR}/examples/buildings/mbf_storage/mbf.building.jsonc"
        "${CMAKE_CURRENT_SOURCE_DIR}/examples/buildings/mbf_water/mbf.building.jsonc"
        "${CMAKE_CURRENT_SOURCE_DIR}/examples/buildings/mbf_sewage/mbf.building.jsonc")
    target_link_libraries(mbf_transformer_test PRIVATE mbf_core)
    target_link_libraries(mbf_slots_test PRIVATE mbf_core)

    add_project_test(mbf_resources_test tests/resources.cpp)
    target_compile_definitions(mbf_resources_test PRIVATE MBF_FIXTURE_ROOT="${CMAKE_CURRENT_BINARY_DIR}")
    target_link_libraries(mbf_resources_test PRIVATE mbf_core)

    add_project_test(mbf_maintenance_turn_test tests/maintenance_turn.cpp)
    target_link_libraries(mbf_maintenance_turn_test PRIVATE mbf_core)

    add_project_test(mbf_connection_orders_test tests/connection_orders.cpp)
    target_link_libraries(mbf_connection_orders_test PRIVATE mbf_core)

    add_project_test(mbf_inventory_service_test tests/inventory_service.cpp)
    target_link_libraries(mbf_inventory_service_test PRIVATE mbf_core)

    add_project_test(mbf_inventory_restore_test tests/inventory_restore.cpp)
    target_link_libraries(mbf_inventory_restore_test PRIVATE mbf_core)
    add_project_test(mbf_construction_test tests/construction.cpp)
    target_link_libraries(mbf_construction_test PRIVATE mbf_core)
    add_project_test(mbf_wear_test tests/wear.cpp)
    target_link_libraries(mbf_wear_test PRIVATE mbf_core)
    add_project_test(mbf_definitions_test tests/definitions.cpp)
    target_compile_definitions(mbf_definitions_test PRIVATE MBF_DEFINITION_EXAMPLE="${CMAKE_CURRENT_SOURCE_DIR}/examples/equipment.jsonc")
    target_link_libraries(mbf_definitions_test PRIVATE mbf_core)
    add_project_test(mbf_packages_test tests/packages.cpp)
    target_link_libraries(mbf_packages_test PRIVATE mbf_core)
    add_test(NAME mbf_validate_example COMMAND mbf_validate "${CMAKE_CURRENT_SOURCE_DIR}/examples/manifest.jsonc")
    add_test(NAME mbf_validate_equipment COMMAND mbf_validate --equipment sample "${CMAKE_CURRENT_SOURCE_DIR}/examples/equipment.jsonc")
    add_test(NAME mbf_validate_wrong_owner COMMAND mbf_validate --equipment other "${CMAKE_CURRENT_SOURCE_DIR}/examples/equipment.jsonc")
    set_tests_properties(mbf_validate_wrong_owner PROPERTIES WILL_FAIL TRUE)

    add_project_test(mbf_profiles_test tests/profiles.cpp)
    target_sources(mbf_profiles_test PRIVATE tests/resource_families.cpp tests/selectors.cpp)
    target_compile_definitions(mbf_profiles_test PRIVATE
        MBF_PACKAGE_EXAMPLE="${CMAKE_CURRENT_SOURCE_DIR}/examples/package"
        MBF_VALIDATOR="$<TARGET_FILE:mbf_validate>"
        MBF_FIXTURE_ROOT="${CMAKE_CURRENT_BINARY_DIR}")
    target_link_libraries(mbf_profiles_test PRIVATE mbf_core)
    add_dependencies(mbf_profiles_test mbf_validate)
    add_test(NAME mbf_validate_package COMMAND mbf_validate
        "${CMAKE_CURRENT_SOURCE_DIR}/examples/package/manifest.jsonc")
    add_test(NAME mbf_validate_profiles COMMAND mbf_validate --profiles
        "${CMAKE_CURRENT_SOURCE_DIR}/examples/package/buildings.jsonc")

    add_project_test(mbf_package_loader_test tests/package_loader.cpp)
    target_compile_definitions(mbf_package_loader_test PRIVATE MBF_FIXTURE_ROOT="${CMAKE_CURRENT_BINARY_DIR}")
    target_link_libraries(mbf_package_loader_test PRIVATE mbf_core)

    add_project_test(mbf_inventory_test tests/inventory.cpp)
    target_link_libraries(mbf_inventory_test PRIVATE mbf_core)

    add_project_test(mbf_equipment_panel_test tests/equipment_panel.cpp)
    add_project_test(mbf_inventory_events_test tests/inventory_events.cpp)
    target_link_libraries(mbf_inventory_events_test PRIVATE mbf_core)
    add_project_test(mbf_native_status_test tests/native_status.cpp)
    target_link_libraries(mbf_native_status_test PRIVATE mbf_core)
    add_project_test(mbf_grid_test tests/grid.cpp)
    target_sources(mbf_grid_test PRIVATE tests/effect_preview.cpp)
    target_link_libraries(mbf_grid_test PRIVATE mbf_core)
    add_project_test(mbf_module_section_test tests/module_section.cpp)
    target_link_libraries(mbf_module_section_test PRIVATE mbf_core)
    target_link_libraries(mbf_equipment_panel_test PRIVATE mbf_core)

    foreach(adapter people storage utilities)
        add_project_test(mbf_native_${adapter}_test tests/native_${adapter}.cpp)
        target_link_libraries(mbf_native_${adapter}_test PRIVATE mbf_core)
    endforeach()
    target_sources(mbf_native_storage_test PRIVATE src/native_storage_hooks.asm tests/native_transfer_probe.asm tests/native_transfer_probe.cpp)
    target_sources(mbf_native_utilities_test PRIVATE src/native_utilities_registers.asm tests/native_utilities_probe.asm)
    target_compile_definitions(mbf_native_utilities_test PRIVATE MBF_UTILITY_PROBE)
    add_project_test(mbf_native_power_test tests/native_power.cpp)
    target_sources(mbf_native_power_test PRIVATE src/native_power.asm tests/native_power_probe.asm)
    target_link_libraries(mbf_native_power_test PRIVATE mbf_core)
    add_project_test(mbf_builtin_properties_test tests/builtin_properties.cpp)
    target_link_libraries(mbf_builtin_properties_test PRIVATE mbf_core)
    add_project_test(mbf_modifiers_test tests/modifiers.cpp)
    target_link_libraries(mbf_modifiers_test PRIVATE mbf_core)

    add_project_test(mbf_save_codec_test tests/save_codec.cpp)
    target_link_libraries(mbf_save_codec_test PRIVATE mbf_core)

    add_project_test(mbf_building_identity_test tests/building_identity.cpp)
    target_link_libraries(mbf_building_identity_test PRIVATE mbf_core)

    add_project_test(mbf_save_compatibility_test tests/save_compatibility.cpp)
    target_compile_definitions(mbf_save_compatibility_test PRIVATE MBF_FIXTURE_ROOT="${CMAKE_CURRENT_BINARY_DIR}")
    target_link_libraries(mbf_save_compatibility_test PRIVATE mbf_save_files)
    add_project_test(mbf_zip_inventory_test tests/zip_inventory.cpp)
    target_compile_definitions(mbf_zip_inventory_test PRIVATE MBF_FIXTURE_ROOT="${CMAKE_CURRENT_BINARY_DIR}")
    target_link_libraries(mbf_zip_inventory_test PRIVATE mbf_save_files miniz::miniz)

    add_project_test(mbf_save_files_test tests/save_transaction.cpp)
    target_compile_definitions(mbf_save_files_test PRIVATE MBF_FIXTURE_ROOT="${CMAKE_CURRENT_BINARY_DIR}")
    target_link_libraries(mbf_save_files_test PRIVATE mbf_save_files)

    add_library(mbf_save_probe MODULE tests/save_probe.cpp)
    target_link_libraries(mbf_save_probe PRIVATE mbf_save_files)
    add_executable(mbf_save_restart tests/save_restart.cpp)
    target_compile_definitions(mbf_save_restart PRIVATE MBF_FIXTURE_ROOT="${CMAKE_CURRENT_BINARY_DIR}")
    target_link_libraries(mbf_save_restart PRIVATE mbf_save_files)
    add_test(NAME mbf_save_restart_test COMMAND "${CMAKE_COMMAND}"
        "-Dprogram=$<TARGET_FILE:mbf_save_restart>" -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/save_restart.cmake")

    add_project_test(mbf_equipment_test tests/equipment.cpp)
    target_link_libraries(mbf_equipment_test PRIVATE mbf_core)

    if(BUILD_INTEGRATION)
        add_library(mbf_example_provider MODULE examples/providers/provider.cpp)
        target_link_libraries(mbf_example_provider PRIVATE Tesmio::Api ModularFramework::Api)
        set(provider_fixtures "${CMAKE_CURRENT_BINARY_DIR}/provider-fixtures")
        configure_file(examples/providers/provider/manifest.jsonc "${provider_fixtures}/101/mbf/manifest.jsonc" COPYONLY)
        foreach(part manifest buildings equipment)
            configure_file("examples/providers/consumer/${part}.jsonc" "${provider_fixtures}/100/mbf/${part}.jsonc" COPYONLY)
        endforeach()
        file(MAKE_DIRECTORY "${provider_fixtures}/900/plant")
        file(WRITE "${provider_fixtures}/900/plant/building.ini" "$TYPE_FACTORY\n")
        add_executable(mbf_native_lookups EXCLUDE_FROM_ALL benchmarks/native_lookups.cpp)
        target_link_libraries(mbf_native_lookups PRIVATE mbf_loader)
        add_executable(mbf_provider_sites EXCLUDE_FROM_ALL benchmarks/provider_sites.cpp examples/providers/provider.cpp)
        target_link_libraries(mbf_provider_sites PRIVATE mbf_core Tesmio::Api)
        target_compile_definitions(mbf_provider_sites PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
        add_project_test(mbf_example_provider_test tests/example_provider.cpp)
        target_sources(mbf_example_provider_test PRIVATE examples/providers/provider.cpp)
        target_link_libraries(mbf_example_provider_test PRIVATE mbf_core Tesmio::Api)
        target_compile_definitions(mbf_example_provider_test PRIVATE MBF_PROVIDER_FIXTURES="${provider_fixtures}" NOMINMAX WIN32_LEAN_AND_MEAN)
        add_project_test(mbf_construction_probe_test tests/native_construction.cpp)
        target_link_libraries(mbf_construction_probe_test PRIVATE mbf_loader mbf_probes)
        add_project_test(mbf_waste_probe_test tests/native_waste.cpp)
        target_sources(mbf_waste_probe_test PRIVATE tests/waste_generation.asm)
        target_link_libraries(mbf_waste_probe_test PRIVATE mbf_loader mbf_probes)
        add_project_test(mbf_native_grid_test tests/native_grid.cpp)
        target_link_libraries(mbf_native_grid_test PRIVATE mbf_loader miniz::miniz)
        add_project_test(mbf_module_icons_test tests/module_icons.cpp)
        target_link_libraries(mbf_module_icons_test PRIVATE mbf_loader)
        target_compile_definitions(mbf_module_icons_test PRIVATE MBF_FIXTURE_ROOT="${CMAKE_CURRENT_BINARY_DIR}")
        foreach(adapter IN LISTS native_adapters)
            set(target mbf_${adapter}_test)
            add_project_test(${target} tests/${adapter}.cpp)
            target_sources(${target} PRIVATE tests/${adapter}.asm src/${adapter}.cpp src/${adapter}.asm)
            target_link_libraries(${target} PRIVATE mbf_core Tesmio::Api)
        endforeach()
        add_project_test(mbf_native_people_hooks_test tests/native_people_hooks.cpp)
        target_sources(mbf_native_people_hooks_test PRIVATE tests/native_people_hooks.asm)
        target_link_libraries(mbf_native_people_hooks_test PRIVATE mbf_loader)
        add_project_test(mbf_native_production_test tests/native_production.cpp)
        target_sources(mbf_native_production_test PRIVATE tests/production_recipe.cpp tests/mine_workday.asm)
        target_link_libraries(mbf_native_production_test PRIVATE mbf_loader)
        add_project_test(mbf_native_wear_test tests/native_wear.cpp)
        target_link_libraries(mbf_native_wear_test PRIVATE mbf_loader)
        add_project_test(mbf_native_repair_test tests/native_repair.cpp)
        target_link_libraries(mbf_native_repair_test PRIVATE mbf_loader)
        add_test(NAME mbf_native_materials_test COMMAND mbf_native_repair_test "[materials]")
        add_test(NAME mbf_native_undelivered_test COMMAND mbf_native_repair_test "[undelivered]")
        add_test(NAME mbf_native_repair_free_test COMMAND mbf_native_repair_test "[free]")
        add_test(NAME mbf_native_repair_off_test COMMAND mbf_native_repair_test "[off]")
        add_test(NAME mbf_native_machine_repair_test COMMAND mbf_native_repair_test "[machines]")
        add_test(NAME mbf_native_completion_test COMMAND mbf_native_repair_test "[completion]")
        add_test(NAME mbf_native_category_test COMMAND mbf_native_repair_test "[category]")
        add_test(NAME mbf_native_scan_test COMMAND mbf_native_repair_test "[scan]")
        add_test(NAME mbf_native_priority_test COMMAND mbf_native_repair_test "[priority]")
        add_test(NAME mbf_native_priority_off_test COMMAND mbf_native_repair_test "[nopriority]")
        add_project_test(mbf_native_actions_test tests/native_actions.cpp)
        target_link_libraries(mbf_native_actions_test PRIVATE mbf_loader)
        add_project_test(mbf_sdk_test tests/sdk.cpp)
        target_link_libraries(mbf_sdk_test PRIVATE mbf_loader)
        target_include_directories(mbf_sdk_test SYSTEM PRIVATE third_party/construction-resources)
    endif()
endif()

if(ENABLE_BENCHMARKS)
    add_executable(offline_benchmark benchmarks/slot_validation.cpp)
    target_link_libraries(offline_benchmark PRIVATE mbf_core benchmark::benchmark_main)
endif()
