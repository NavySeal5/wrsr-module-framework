include("${CMAKE_CURRENT_LIST_DIR}/ModularFrameworkApi.cmake")

add_library(mbf_core STATIC src/slot_validation.cpp)
target_include_directories(mbf_core PUBLIC src)
target_compile_features(mbf_core PUBLIC cxx_std_20)

if(BUILD_TESTING)
    enable_language(C)
    add_project_test(mbf_api_test tests/api.cpp)
    target_sources(mbf_api_test PRIVATE tests/provider.c)
    target_compile_features(mbf_api_test PRIVATE c_std_11)
    target_compile_definitions(mbf_api_test PRIVATE MBF_CMAKE_API_VERSION=${MBF_API_VERSION})
    target_link_libraries(mbf_api_test PRIVATE ModularFramework::Api)

    add_project_test(mbf_slots_test tests/slot_validation.cpp)
    target_link_libraries(mbf_slots_test PRIVATE mbf_core)

    if(BUILD_INTEGRATION)
        add_project_test(mbf_sdk_test tests/sdk.cpp)
        target_link_libraries(mbf_sdk_test PRIVATE Tesmio::Api ModularFramework::Api)
    endif()
endif()

if(ENABLE_BENCHMARKS)
    add_executable(offline_benchmark benchmarks/slot_validation.cpp)
    target_link_libraries(offline_benchmark PRIVATE mbf_core benchmark::benchmark_main)
endif()
