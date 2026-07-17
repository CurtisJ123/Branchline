cmake_minimum_required(VERSION 3.16)

project(
    Branchline
    VERSION 0.1.0
    DESCRIPTION "A portable ASCII directory-tree command-line application"
    HOMEPAGE_URL "https://github.com/CurtisJ123/Branchline"
    LANGUAGES CXX
)

include(CTest)
include(GNUInstallDirs)

# Link the Microsoft C/C++ runtime statically so the released Windows
# executable does not require users to install the Visual C++ Redistributable.
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY
        "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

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

install(
    FILES README.md LICENSE
    DESTINATION "${CMAKE_INSTALL_DOCDIR}"
)

set(CPACK_PACKAGE_NAME "Branchline")
set(CPACK_PACKAGE_VENDOR "Branchline contributors")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "${PROJECT_DESCRIPTION}")
set(CPACK_PACKAGE_HOMEPAGE_URL "${PROJECT_HOMEPAGE_URL}")
set(CPACK_PACKAGE_INSTALL_DIRECTORY "Branchline")
set(CPACK_PACKAGE_FILE_NAME
    "branchline-${PROJECT_VERSION}-${CMAKE_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR}")
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE")
set(CPACK_VERBATIM_VARIABLES YES)

# The release workflow explicitly selects the archive format for each OS.
# This default keeps `cpack` useful for developers outside that workflow.
if(WIN32)
    set(CPACK_GENERATOR "ZIP")
else()
    set(CPACK_GENERATOR "TGZ")
endif()

# The Windows release job also selects the NSIS generator to create an
# uninstallable setup program with an opt-in PATH update.
set(CPACK_NSIS_DISPLAY_NAME "Branchline")
set(CPACK_NSIS_PACKAGE_NAME "Branchline")
set(CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL ON)
set(CPACK_NSIS_MODIFY_PATH ON)
set(CPACK_NSIS_HELP_LINK "${PROJECT_HOMEPAGE_URL}/issues")
set(CPACK_NSIS_URL_INFO_ABOUT "${PROJECT_HOMEPAGE_URL}")
set(CPACK_NSIS_CONTACT "${PROJECT_HOMEPAGE_URL}/issues")
set(CPACK_NSIS_MANIFEST_DPI_AWARE ON)

include(CPack)
