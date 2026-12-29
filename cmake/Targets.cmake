include("${CMAKE_CURRENT_LIST_DIR}/ModularFrameworkApi.cmake")

add_library(mbf_core STATIC src/slot_validation.cpp src/equipment.cpp src/building_modules.cpp src/grid.cpp src/install_recipe.cpp src/inventory.cpp src/profile_cache.cpp
            src/modifiers.cpp src/effects.cpp src/save_codec.cpp src/building_identity.cpp src/equipment_panel.cpp src/equipment_dialog.cpp src/inventory_service.cpp src/construction.cpp src/wear.cpp src/definitions.cpp src/packages.cpp src/production.cpp src/production_test.cpp src/building_wear.cpp src/package_loader.cpp)
target_link_libraries(mbf_core PUBLIC ModularFramework::Api)
target_sources(mbf_core PRIVATE src/transformer.cpp src/profiles.cpp src/connection_orders.cpp src/resource_requests.cpp
               src/building_scan.cpp)
target_include_directories(mbf_core PUBLIC src)
target_compile_features(mbf_core PUBLIC cxx_std_20)

add_library(mbf_save_files STATIC src/save_transaction.cpp src/inventory_file.cpp src/snapshot_files.cpp)
target_link_libraries(mbf_save_files PUBLIC mbf_core ole32 crypt32)

add_executable(mbf_validate src/validate.cpp)
target_compile_definitions(mbf_validate PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(mbf_validate PRIVATE mbf_core)

if(BUILD_INTEGRATION)
    set(MBF_IMGUI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../wrsr-vehicle-production-manager/third_party/imgui" CACHE PATH "Dear ImGui 1.92.8 sources")
    add_library(mbf_imgui STATIC
        "${MBF_IMGUI_DIR}/imgui.cpp" "${MBF_IMGUI_DIR}/imgui_draw.cpp"
        "${MBF_IMGUI_DIR}/imgui_tables.cpp" "${MBF_IMGUI_DIR}/imgui_widgets.cpp"
        "${MBF_IMGUI_DIR}/backends/imgui_impl_dx11.cpp")
    target_include_directories(mbf_imgui SYSTEM PUBLIC "${MBF_IMGUI_DIR}")
    target_compile_definitions(mbf_imgui PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_link_libraries(mbf_imgui PUBLIC d3d11 dxgi d3dcompiler)
    configure_file("${MBF_IMGUI_DIR}/LICENSE.txt" Dear-ImGui-LICENSE.txt COPYONLY)
    add_library(mbf_loader OBJECT src/installer.cpp src/overlay.cpp src/spot_overlay.cpp src/plugin.cpp src/native_section.cpp src/native_inventory.cpp src/native_grid.cpp src/native_waste.cpp src/native_construction.cpp src/native_installation.cpp src/native_actions.cpp src/native_production.cpp src/native_wear.cpp)
    set(VUE_SDK "${CMAKE_CURRENT_SOURCE_DIR}/../wrsr-vanilla-ui-extender" CACHE PATH "Vanilla UI Extender 1.21 or later headers")
    target_sources(mbf_loader PRIVATE src/native_transformer.cpp src/library_window.cpp src/overlay_panel.cpp src/module_icons.cpp)
    target_include_directories(mbf_loader SYSTEM PUBLIC "${VUE_SDK}")
    target_include_directories(mbf_loader SYSTEM PRIVATE third_party/construction-resources)
    target_compile_definitions(mbf_loader PRIVATE MBF_PLUGIN_VERSION="${PROJECT_VERSION}")
    target_link_libraries(mbf_loader PUBLIC mbf_core mbf_save_files Tesmio::Api crypt32 mbf_imgui windowscodecs ole32)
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
    add_project_test(mbf_grid_test tests/grid.cpp)
    target_link_libraries(mbf_grid_test PRIVATE mbf_core)
    add_project_test(mbf_module_section_test tests/module_section.cpp)
    target_link_libraries(mbf_module_section_test PRIVATE mbf_core)
    target_link_libraries(mbf_equipment_panel_test PRIVATE mbf_core)

    add_project_test(mbf_modifiers_test tests/modifiers.cpp)
    target_link_libraries(mbf_modifiers_test PRIVATE mbf_core)

    add_project_test(mbf_save_codec_test tests/save_codec.cpp)
    target_link_libraries(mbf_save_codec_test PRIVATE mbf_core)

    add_project_test(mbf_building_identity_test tests/building_identity.cpp)
    target_link_libraries(mbf_building_identity_test PRIVATE mbf_core)

    add_project_test(mbf_save_compatibility_test tests/save_compatibility.cpp)
    target_compile_definitions(mbf_save_compatibility_test PRIVATE MBF_FIXTURE_ROOT="${CMAKE_CURRENT_BINARY_DIR}")
    target_link_libraries(mbf_save_compatibility_test PRIVATE mbf_save_files)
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
        add_project_test(mbf_construction_probe_test tests/native_construction.cpp)
        target_link_libraries(mbf_construction_probe_test PRIVATE mbf_loader)
        add_project_test(mbf_waste_probe_test tests/native_waste.cpp)
        target_link_libraries(mbf_waste_probe_test PRIVATE mbf_loader)
        add_project_test(mbf_native_grid_test tests/native_grid.cpp)
        target_link_libraries(mbf_native_grid_test PRIVATE mbf_loader)
        add_project_test(mbf_module_icons_test tests/module_icons.cpp)
        target_link_libraries(mbf_module_icons_test PRIVATE mbf_loader)
        target_compile_definitions(mbf_module_icons_test PRIVATE MBF_FIXTURE_ROOT="${CMAKE_CURRENT_BINARY_DIR}")
        add_project_test(mbf_native_production_test tests/native_production.cpp)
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
