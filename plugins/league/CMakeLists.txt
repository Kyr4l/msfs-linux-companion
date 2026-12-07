# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Kyr4l
# League of Legends on the MCDU, a plugin for msfs-linux-companion. See README.md.
cmake_minimum_required(VERSION 3.20)
project(league-plugin LANGUAGES CXX)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
if(NOT DEFINED COMPANION_SOURCE_DIR)
  get_filename_component(COMPANION_SOURCE_DIR "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
endif()
include(${COMPANION_SOURCE_DIR}/cmake/CompanionPlugin.cmake)
companion_add_plugin(league src/Plugin.cpp src/Pages.cpp src/Riot.cpp src/Service.cpp src/History.cpp)
find_package(Threads REQUIRED)
target_link_libraries(league PRIVATE Threads::Threads)
