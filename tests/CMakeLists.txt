set(branchline_test_targets
    cli_tests
    tree_tests
    wildcard_tests
)

foreach(test_target IN LISTS branchline_test_targets)
    add_executable(${test_target} "${test_target}.cpp")
    target_link_libraries(${test_target} PRIVATE Branchline::core)
    target_compile_features(${test_target} PRIVATE cxx_std_17)
    set_target_properties(${test_target} PROPERTIES CXX_EXTENSIONS OFF)
    branchline_enable_warnings(${test_target})
    add_test(NAME ${test_target} COMMAND ${test_target})
endforeach()

add_test(
    NAME branchline_integration
    COMMAND
        "${CMAKE_COMMAND}"
        "-DBRANCHLINE_EXE=$<TARGET_FILE:branchline>"
        "-DEXPECTED_VERSION=${PROJECT_VERSION}"
        "-DTEST_TEMP_DIR=${CMAKE_CURRENT_BINARY_DIR}/branchline-integration-$<CONFIG>"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cli_integration.cmake"
)
set_tests_properties(branchline_integration PROPERTIES
    LABELS integration
    TIMEOUT 30
)
