# exponentialcms-client-cpp: the standard C++ client of the Exponential content REST API.
#
#   cmake -B build && cmake --build build && ctest --test-dir build
#
# The library (C++17, also C++20 and 23) needs nlohmann/json 3.2 or later, and libcurl 7.62 or later for the default
# transport (-DEXPONENTIALCMS_CPP_WITH_CURL=OFF builds it without; every Client then needs a Transport of its own).
# Installs the CMake package ExponentialCMSCpp (target ExponentialCMSCpp::ExponentialCMSCpp) and exponentialcms-cpp.pc.
#
# SPDX-FileCopyrightText: 2026 7x (se7enx.com), Exponential Foundation and 7x
# SPDX-License-Identifier: MIT OR LGPL-2.1-or-later OR GPL-2.0-or-later
cmake_minimum_required(VERSION 3.16)

file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" EXP_VERSION LIMIT_COUNT 1)
project(ExponentialCMSCpp
    VERSION ${EXP_VERSION}
    DESCRIPTION "Standard C++ client of the Exponential CMS content REST API"
    HOMEPAGE_URL "https://github.com/se7enxweb/exponentialcms-client-cpp"
    LANGUAGES CXX)

if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
    set(EXP_TOP_LEVEL ON)
else()
    set(EXP_TOP_LEVEL OFF)
endif()

option(EXPONENTIALCMS_CPP_WITH_CURL "Build the libcurl transport (the default of a Client)" ON)
option(EXPONENTIALCMS_CPP_BUILD_TESTS "Build the tests" ${EXP_TOP_LEVEL})
option(EXPONENTIALCMS_CPP_BUILD_EXAMPLES "Build expcat, the example program" ${EXP_TOP_LEVEL})
option(EXPONENTIALCMS_CPP_INSTALL "Install the library, the headers, the CMake package and the pkg-config file" ON)
option(EXPONENTIALCMS_CPP_WERROR "Treat compiler warnings as errors" OFF)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

find_package(nlohmann_json 3.2 CONFIG REQUIRED)
find_package(Threads REQUIRED)
if(EXPONENTIALCMS_CPP_WITH_CURL)
    find_package(CURL 7.62 REQUIRED)
    set(EXPONENTIALCMS_CPP_HAS_CURL 1)
else()
    set(EXPONENTIALCMS_CPP_HAS_CURL 0)
endif()

configure_file(cmake/version.hpp.in "${PROJECT_BINARY_DIR}/include/exponential/version.hpp" @ONLY)

add_library(exponentialcms-cpp
    src/api.cpp
    src/client.cpp)
if(EXPONENTIALCMS_CPP_WITH_CURL)
    target_sources(exponentialcms-cpp PRIVATE src/curl_transport.cpp)
    target_link_libraries(exponentialcms-cpp PRIVATE CURL::libcurl)
endif()
add_library(ExponentialCMSCpp::ExponentialCMSCpp ALIAS exponentialcms-cpp)

target_compile_features(exponentialcms-cpp PUBLIC cxx_std_17)
target_include_directories(exponentialcms-cpp
    PUBLIC
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${PROJECT_BINARY_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    PRIVATE
        ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(exponentialcms-cpp PUBLIC nlohmann_json::nlohmann_json Threads::Threads)
set_target_properties(exponentialcms-cpp PROPERTIES
    EXPORT_NAME ExponentialCMSCpp
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PROJECT_VERSION}
    WINDOWS_EXPORT_ALL_SYMBOLS ON
    POSITION_INDEPENDENT_CODE ON)

set(EXP_WARNINGS
    $<$<CXX_COMPILER_ID:MSVC>:/W4 /utf-8 /permissive->
    $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wall -Wextra -Wpedantic>)
if(EXPONENTIALCMS_CPP_WERROR)
    list(APPEND EXP_WARNINGS $<$<CXX_COMPILER_ID:MSVC>:/WX> $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Werror>)
endif()
target_compile_options(exponentialcms-cpp PRIVATE ${EXP_WARNINGS})

if(EXPONENTIALCMS_CPP_BUILD_EXAMPLES)
    add_executable(expcat examples/expcat/main.cpp)
    target_link_libraries(expcat PRIVATE ExponentialCMSCpp::ExponentialCMSCpp)
    target_compile_options(expcat PRIVATE ${EXP_WARNINGS})
endif()

if(EXPONENTIALCMS_CPP_BUILD_TESTS)
    enable_testing()
    find_package(doctest CONFIG QUIET)
    if(NOT doctest_FOUND)
        include(FetchContent)
        FetchContent_Declare(doctest
            URL https://github.com/doctest/doctest/archive/refs/tags/v2.4.11.tar.gz
            URL_HASH SHA256=632ed2c05a7f53fa961381497bf8069093f0d6628c5f26286161fbd32a560186)
        set(DOCTEST_NO_INSTALL ON CACHE BOOL "" FORCE)
        FetchContent_MakeAvailable(doctest)
    endif()
    add_executable(exponentialcms_cpp_tests tests/test_main.cpp tests/test_client.cpp tests/test_curl.cpp)
    target_link_libraries(exponentialcms_cpp_tests PRIVATE ExponentialCMSCpp::ExponentialCMSCpp doctest::doctest)
    target_compile_definitions(exponentialcms_cpp_tests PRIVATE EXP_FIXTURES_DIR="${PROJECT_SOURCE_DIR}/tests/fixtures")
    target_compile_options(exponentialcms_cpp_tests PRIVATE ${EXP_WARNINGS}
        # doctest 2.4 includes <ciso646>, which libstdc++ 15 flags with a #warning from C++20 on
        $<$<CXX_COMPILER_ID:Clang,AppleClang>:-Wno-\#warnings> $<$<CXX_COMPILER_ID:GNU>:-Wno-cpp>)
    if(WIN32)
        target_link_libraries(exponentialcms_cpp_tests PRIVATE ws2_32)
    endif()
    add_test(NAME exponentialcms_cpp_tests COMMAND exponentialcms_cpp_tests)
endif()

if(EXPONENTIALCMS_CPP_INSTALL)
    set(EXP_CMAKE_DIR "${CMAKE_INSTALL_LIBDIR}/cmake/ExponentialCMSCpp")
    install(TARGETS exponentialcms-cpp EXPORT ExponentialCMSCppTargets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
        INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
    install(DIRECTORY include/exponential DESTINATION ${CMAKE_INSTALL_INCLUDEDIR} FILES_MATCHING PATTERN "*.hpp")
    install(FILES "${PROJECT_BINARY_DIR}/include/exponential/version.hpp"
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/exponential)
    install(EXPORT ExponentialCMSCppTargets NAMESPACE ExponentialCMSCpp:: DESTINATION ${EXP_CMAKE_DIR})
    configure_package_config_file(cmake/ExponentialCMSCppConfig.cmake.in
        "${PROJECT_BINARY_DIR}/ExponentialCMSCppConfig.cmake" INSTALL_DESTINATION ${EXP_CMAKE_DIR})
    write_basic_package_version_file("${PROJECT_BINARY_DIR}/ExponentialCMSCppConfigVersion.cmake"
        COMPATIBILITY SameMinorVersion)
    install(FILES "${PROJECT_BINARY_DIR}/ExponentialCMSCppConfig.cmake"
                  "${PROJECT_BINARY_DIR}/ExponentialCMSCppConfigVersion.cmake"
            DESTINATION ${EXP_CMAKE_DIR})

    # pkg-config: relocatable (the prefix is found from where the .pc file is)
    if(IS_ABSOLUTE "${CMAKE_INSTALL_LIBDIR}")
        set(EXP_PC_PREFIX "${CMAKE_INSTALL_PREFIX}")
        set(EXP_PC_LIBDIR "${CMAKE_INSTALL_LIBDIR}")
    else()
        file(RELATIVE_PATH EXP_PC_UP "/root/${CMAKE_INSTALL_LIBDIR}/pkgconfig" "/root")
        set(EXP_PC_PREFIX "\${pcfiledir}/${EXP_PC_UP}")
        set(EXP_PC_LIBDIR "\${prefix}/${CMAKE_INSTALL_LIBDIR}")
    endif()
    if(IS_ABSOLUTE "${CMAKE_INSTALL_INCLUDEDIR}")
        set(EXP_PC_INCLUDEDIR "${CMAKE_INSTALL_INCLUDEDIR}")
    else()
        set(EXP_PC_INCLUDEDIR "\${prefix}/${CMAKE_INSTALL_INCLUDEDIR}")
    endif()
    if(EXPONENTIALCMS_CPP_WITH_CURL)
        set(EXP_PC_REQUIRES_PRIVATE "libcurl >= 7.62.0")
    else()
        set(EXP_PC_REQUIRES_PRIVATE "")
    endif()
    configure_file(cmake/exponentialcms-cpp.pc.in "${PROJECT_BINARY_DIR}/exponentialcms-cpp.pc" @ONLY)
    install(FILES "${PROJECT_BINARY_DIR}/exponentialcms-cpp.pc" DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig)

    install(FILES LICENSING.md LICENSE-MIT LICENSE-LGPL-2.1-or-later LICENSE-GPL-2.0-or-later README.md CHANGELOG.md
        DESTINATION ${CMAKE_INSTALL_DOCDIR})
    if(EXPONENTIALCMS_CPP_BUILD_EXAMPLES)
        install(TARGETS expcat RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    endif()
endif()
