# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Kyr4l
# Git on the MCDU, a plugin for msfs-linux-companion. See README.md.
cmake_minimum_required(VERSION 3.20)
project(git-plugin LANGUAGES CXX)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
if(NOT DEFINED COMPANION_SOURCE_DIR)
  get_filename_component(COMPANION_SOURCE_DIR "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
endif()
include(${COMPANION_SOURCE_DIR}/cmake/CompanionPlugin.cmake)
companion_add_plugin(git src/Plugin.cpp src/Pages.cpp src/Service.cpp src/Parse.cpp src/Process.cpp)
find_package(Threads REQUIRED)
target_link_libraries(git PRIVATE Threads::Threads)

# The service and the pages against throwaway repositories, without the program: cmake -DGIT_PLUGIN_TESTS=ON, then ./git_test
option(GIT_PLUGIN_TESTS "Build git_test" OFF)
if(GIT_PLUGIN_TESTS)
  add_executable(git_test tests/git_test.cpp src/Pages.cpp src/Service.cpp src/Parse.cpp src/Process.cpp
    ${COMPANION_SOURCE_DIR}/src/mcdu/McduProtocol.cpp)
  set_target_properties(git_test PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
  target_include_directories(git_test PRIVATE src "${COMPANION_SOURCE_DIR}/src" "${COMPANION_SOURCE_DIR}/third_party")
  target_compile_options(git_test PRIVATE -Wall -Wextra)
  target_link_libraries(git_test PRIVATE Threads::Threads)
endif()
