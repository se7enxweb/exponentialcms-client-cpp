# A program that takes the installed client through find_package (CI: cmake --install, then this with
# CMAKE_PREFIX_PATH; or the vcpkg toolchain with the overlay port in ports/).
# SPDX-FileCopyrightText: 2026 7x (se7enx.com), Exponential Foundation and 7x
# SPDX-License-Identifier: MIT OR LGPL-2.1-or-later OR GPL-2.0-or-later
cmake_minimum_required(VERSION 3.16)
project(consumer LANGUAGES CXX)
find_package(ExponentialCMSCpp CONFIG REQUIRED)
add_executable(consumer main.cpp)
target_link_libraries(consumer PRIVATE ExponentialCMSCpp::ExponentialCMSCpp)
