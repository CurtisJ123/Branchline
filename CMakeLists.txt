cmake_minimum_required(VERSION 3.16)

project(
    Branchline
    VERSION 0.1.0
    DESCRIPTION "A portable ASCII directory-tree command-line application"
    LANGUAGES CXX
)

include(CTest)
include(GNUInstallDirs)

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/version.hpp.in"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/branchline/version.hpp"
    @ONLY
)

function(branchline_enable_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive-)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endfunction()

add_library(branchline_core STATIC
    src/cli.cpp
    src/tree.cpp
    src/wildcard.cpp
)
add_library(Branchline::core ALIAS branchline_core)

target_compile_features(branchline_core PUBLIC cxx_std_17)
target_include_directories(branchline_core
    PUBLIC
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/generated>"
)
set_target_properties(branchline_core PROPERTIES
    CXX_EXTENSIONS OFF
    POSITION_INDEPENDENT_CODE ON
)
branchline_enable_warnings(branchline_core)

add_executable(branchline src/main.cpp)
target_link_libraries(branchline PRIVATE Branchline::core)
target_compile_features(branchline PRIVATE cxx_std_17)
set_target_properties(branchline PROPERTIES CXX_EXTENSIONS OFF)
branchline_enable_warnings(branchline)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()

install(
    TARGETS branchline
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
)
