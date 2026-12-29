# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Kyr4l
cmake_minimum_required(VERSION 3.20)
project(msfs-linux-companion VERSION 0.9.41 LANGUAGES CXX)
# Version MAJOR.MINOR.FEATURE (MINOR up to 99, FEATURE one digit), plus a letter for a release with fixes only:
# 0.9.0 -> fixes 0.9.0a, 0.9.0b -> next feature 0.9.1 (letter cleared). CMake's VERSION takes no letter, so it is here.
set(COMPANION_VERSION_FIX "d")
set(COMPANION_VERSION "${PROJECT_VERSION}${COMPANION_VERSION_FIX}")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
  message(FATAL_ERROR "msfs-linux-companion is Linux only (evdev + Wayland/X11).")
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(GLFW REQUIRED IMPORTED_TARGET glfw3>=3.4)
find_package(OpenGL REQUIRED)
find_package(Threads REQUIRED)

set(IMGUI_DIR ${CMAKE_SOURCE_DIR}/third_party/imgui)
if(NOT EXISTS ${IMGUI_DIR}/imgui.h)
  message(FATAL_ERROR "Dear ImGui submodule missing. Run: git submodule update --init --recursive")
endif()

# An object library: every function of Dear ImGui ends up in the program (a static archive would only bring in what the program itself
# calls), so a plugin can call any of them.
add_library(imgui OBJECT
  ${IMGUI_DIR}/imgui.cpp
  ${IMGUI_DIR}/imgui_draw.cpp
  ${IMGUI_DIR}/imgui_tables.cpp
  ${IMGUI_DIR}/imgui_widgets.cpp
  ${IMGUI_DIR}/imgui_demo.cpp
  ${IMGUI_DIR}/backends/imgui_impl_glfw.cpp
  ${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp
  ${IMGUI_DIR}/misc/cpp/imgui_stdlib.cpp
)
target_include_directories(imgui PUBLIC ${IMGUI_DIR} ${IMGUI_DIR}/backends ${IMGUI_DIR}/misc/cpp)
target_link_libraries(imgui PUBLIC PkgConfig::GLFW OpenGL::GL)

# The UI font (Roboto Medium, Apache-2.0, third_party/fonts), built into the program so it looks the same everywhere.
set(COMPANION_FONT_CPP ${CMAKE_BINARY_DIR}/embedded/font_ui.cpp)
add_custom_command(OUTPUT ${COMPANION_FONT_CPP}
  COMMAND ${CMAKE_COMMAND} -DIN=${CMAKE_SOURCE_DIR}/third_party/fonts/Roboto-Medium.ttf -DOUT=${COMPANION_FONT_CPP} -DNAME=kFontUi -P ${CMAKE_SOURCE_DIR}/cmake/EmbedFile.cmake
  DEPENDS ${CMAKE_SOURCE_DIR}/third_party/fonts/Roboto-Medium.ttf ${CMAKE_SOURCE_DIR}/cmake/EmbedFile.cmake
  COMMENT "Embedding the UI font")

add_executable(msfs-linux-companion
  ${COMPANION_FONT_CPP}
  src/ui/Theme.cpp
  src/main.cpp
  src/sim/SimConnectClient.cpp
  src/sim/SimBridge.cpp
  src/input/Evdev.cpp
  src/haptics/WinwingHid.cpp
  src/haptics/Haptics.cpp
  src/app/Profile.cpp
  src/app/Catalog.cpp
  src/app/AutoCatalog.cpp
  src/app/SimPackages.cpp
  src/sim/FsArchive.cpp
  src/app/AxisTargets.cpp
  src/app/Guide.cpp
  src/app/CockpitWatch.cpp
  src/app/Keypad.cpp
  src/app/DynamicLights.cpp
  src/app/Lights.cpp
  src/app/BindingView.cpp
  src/app/Engine.cpp
  src/app/LeverZones.cpp
  src/app/MsfsControls.cpp
  src/app/Script.cpp
  src/app/Paths.cpp
  src/ui/Ui.cpp
  src/ui/UiHome.cpp
  src/ui/UiProfiles.cpp
  src/ui/AppContext.cpp
  src/ui/UiBindings.cpp
  src/ui/UiCalibration.cpp
  src/ui/UiCatalog.cpp
  src/ui/UiCockpit.cpp
  src/ui/UiDevices.cpp
  src/ui/UiGuides.cpp
  src/ui/UiSettings.cpp
  src/ui/UiVibration.cpp
  src/ui/UiDesktop.cpp
  src/ui/UiMcdu.cpp
  src/ui/UiPanels.cpp
  src/ui/UiX52.cpp
  src/ui/UiFcuMapping.cpp
  src/ui/UiLights.cpp
  src/ui/UiGamepad.cpp
  src/plugin/PluginManager.cpp
  src/api/GameApi.cpp
  src/api/GameApiPages.cpp
  src/desktop/AmgpImport.cpp
  src/desktop/AudioControl.cpp
  src/desktop/Autostart.cpp
  src/desktop/DesktopEngine.cpp
  src/desktop/Gamepad.cpp
  src/desktop/DesktopLauncher.cpp
  src/desktop/DesktopService.cpp
  src/desktop/DiscordActivity.cpp
  src/desktop/DiscordPresence.cpp
  src/desktop/ProgressTracker.cpp
  src/desktop/ProgressWatcher.cpp
  src/desktop/MediaControl.cpp
  src/desktop/Pinger.cpp
  src/desktop/VoiceLevel.cpp
  src/desktop/SdBus.cpp
  src/desktop/SimPresence.cpp
  src/desktop/SingleInstance.cpp
  src/desktop/Tray.cpp
  src/desktop/Uinput.cpp
  src/mcdu/AvionicsPages.cpp
  src/mcdu/McduPages.cpp
  src/mcdu/McduPagesAirbus.cpp
  src/mcdu/McduProtocol.cpp
  src/mcdu/McduService.cpp
  src/mcdu/Terminal.cpp
  src/fcu/FcuProtocol.cpp
  src/fcu/FcuAircraft.cpp
  src/fcu/FcuService.cpp
  src/x52/X52Protocol.cpp
  src/x52/X52Pages.cpp
  src/x52/X52Service.cpp
  src/mcdu/Metar.cpp
  src/mcdu/WeatherClient.cpp
  src/util/Http.cpp
  src/mcdu/McduSimLink.cpp
  src/mcdu/SystemInfo.cpp
  src/mcdu/ScreenReader.cpp
  src/mcdu/McduFont.cpp
  src/mcdu/ScreenMirror.cpp
  src/mcdu/GlyphLearn.cpp
  src/mcdu/X11Capture.cpp
)
target_include_directories(msfs-linux-companion PRIVATE src third_party)
target_link_libraries(msfs-linux-companion PRIVATE imgui Threads::Threads ${CMAKE_DL_LIBS})
# Wayland frame callbacks: the window draws at the refresh rate of the screen it is on (src/main.cpp); without it, the fastest screen's
pkg_check_modules(WAYLAND_CLIENT IMPORTED_TARGET wayland-client)
if(WAYLAND_CLIENT_FOUND)
  target_link_libraries(msfs-linux-companion PRIVATE PkgConfig::WAYLAND_CLIENT)
  target_compile_definitions(msfs-linux-companion PRIVATE LR_HAVE_WAYLAND=1)
endif()
# Plugins (src/plugin/Plugin.hpp) are loaded into the program and use its functions: they are exported.
set_target_properties(msfs-linux-companion PROPERTIES ENABLE_EXPORTS ON)
target_compile_definitions(msfs-linux-companion PRIVATE
  COMPANION_VERSION="${COMPANION_VERSION}"
  COMPANION_SOURCE_DATA_DIR="${CMAKE_SOURCE_DIR}/data"
)
target_compile_options(msfs-linux-companion PRIVATE -Wall -Wextra -Wno-unused-parameter)

option(COMPANION_UI_LINT "Developer build: report Dear ImGui widget id conflicts and recoverable errors on stderr (src/ui/UiLint.hpp)" OFF)
if(COMPANION_UI_LINT)
  target_compile_definitions(imgui PUBLIC IMGUI_ENABLE_TEST_ENGINE)
  target_compile_definitions(msfs-linux-companion PRIVATE COMPANION_UI_LINT)
  target_sources(msfs-linux-companion PRIVATE src/ui/UiLint.cpp)
endif()

option(COMPANION_STATIC_CXX "Link libstdc++ and libgcc statically (for portable AppImage builds)" OFF)
if(COMPANION_STATIC_CXX)
  target_link_options(msfs-linux-companion PRIVATE -static-libstdc++ -static-libgcc)
endif()

install(TARGETS msfs-linux-companion RUNTIME DESTINATION bin)
install(DIRECTORY data/ DESTINATION share/msfs-linux-companion/data)
install(DIRECTORY DESTINATION lib/msfs-linux-companion/plugins)
install(FILES packaging/msfs-linux-companion.desktop DESTINATION share/applications)
install(FILES LICENSE THIRD_PARTY_NOTICES.md DESTINATION share/licenses/msfs-linux-companion)
install(FILES third_party/imgui/LICENSE.txt DESTINATION share/licenses/msfs-linux-companion RENAME LICENSE.imgui)
install(FILES third_party/nlohmann/LICENSE.MIT DESTINATION share/licenses/msfs-linux-companion RENAME LICENSE.nlohmann-json)
install(FILES third_party/fonts/LICENSE.Apache-2.0.txt DESTINATION share/licenses/msfs-linux-companion RENAME LICENSE.roboto-font)
install(FILES packaging/icons/msfs-linux-companion.svg DESTINATION share/icons/hicolor/scalable/apps)
foreach(size 16 32 48 64 128 256 512)
  install(FILES packaging/icons/msfs-linux-companion-${size}.png DESTINATION share/icons/hicolor/${size}x${size}/apps RENAME msfs-linux-companion.png)
endforeach()

option(COMPANION_BUILD_TESTS "Build the config compatibility test (ctest)" ON)
if(COMPANION_BUILD_TESTS)
  enable_testing()
  add_executable(config_roundtrip tests/config_roundtrip.cpp src/app/Profile.cpp src/input/Evdev.cpp)
  target_include_directories(config_roundtrip PRIVATE src third_party)
  target_link_libraries(config_roundtrip PRIVATE Threads::Threads)
  target_compile_definitions(config_roundtrip PRIVATE COMPANION_TEST_FIXTURES="${CMAKE_SOURCE_DIR}/tests/fixtures")
  add_test(NAME config_roundtrip COMMAND config_roundtrip)
  # the Gamepad mode: the mapping, the engine with a fake pad, the config file (no device is ever made)
  add_executable(gamepad tests/gamepad.cpp src/desktop/Gamepad.cpp src/app/Profile.cpp src/input/Evdev.cpp)
  target_include_directories(gamepad PRIVATE src third_party)
  target_link_libraries(gamepad PRIVATE Threads::Threads)
  add_test(NAME gamepad COMMAND gamepad)
  add_executable(axis_engine tests/axis_engine.cpp src/app/Engine.cpp src/app/LeverZones.cpp src/app/Profile.cpp src/app/Paths.cpp src/input/Evdev.cpp
                 src/sim/SimBridge.cpp src/sim/SimConnectClient.cpp)
  target_include_directories(axis_engine PRIVATE src third_party)
  target_link_libraries(axis_engine PRIVATE Threads::Threads)
  add_test(NAME axis_engine COMMAND axis_engine)
  add_executable(live_catalog tests/live_catalog.cpp src/app/Catalog.cpp src/app/AxisTargets.cpp src/app/Profile.cpp src/input/Evdev.cpp src/sim/SimConnectClient.cpp)
  target_include_directories(live_catalog PRIVATE src third_party)
  target_link_libraries(live_catalog PRIVATE Threads::Threads)
  add_test(NAME live_catalog COMMAND live_catalog)
  # the Game API: its page model, and the server talked to over a socket of this computer as a game mod would
  add_executable(game_api tests/game_api.cpp src/api/GameApi.cpp src/api/GameApiPages.cpp src/mcdu/McduProtocol.cpp src/fcu/FcuProtocol.cpp)
  target_include_directories(game_api PRIVATE src third_party)
  target_link_libraries(game_api PRIVATE Threads::Threads)
  add_test(NAME game_api COMMAND game_api)
  # the MCDU protocol and pages, the antiMicroX import and the desktop engine: no hardware, no window
  add_executable(desktop_mcdu tests/desktop_mcdu.cpp src/mcdu/AvionicsPages.cpp src/desktop/AmgpImport.cpp src/desktop/AudioControl.cpp src/desktop/DesktopEngine.cpp src/desktop/DesktopLauncher.cpp src/desktop/ProgressTracker.cpp src/desktop/SdBus.cpp src/mcdu/McduPages.cpp src/mcdu/McduPagesAirbus.cpp src/mcdu/McduProtocol.cpp src/mcdu/Terminal.cpp
                 src/mcdu/McduSimLink.cpp src/mcdu/Metar.cpp src/mcdu/SystemInfo.cpp src/mcdu/ScreenReader.cpp src/mcdu/GlyphLearn.cpp src/mcdu/McduFont.cpp src/input/Evdev.cpp src/app/Lights.cpp src/app/Paths.cpp src/haptics/WinwingHid.cpp src/fcu/FcuProtocol.cpp)
  # reads captured pop-out pictures (.ppm) with the character samples of this machine: a developer tool, not a test
  add_executable(mcdu_read tests/mcdu_read.cpp src/mcdu/ScreenReader.cpp src/mcdu/GlyphLearn.cpp src/mcdu/McduProtocol.cpp)
  target_include_directories(desktop_mcdu PRIVATE src third_party)
  target_include_directories(mcdu_read PRIVATE src)
  # shows candidate symbols and brightness steps on a plugged-in MCDU (the companion must be closed): a developer tool
  add_executable(mcdu_glyphs tests/mcdu_glyphs.cpp src/mcdu/McduProtocol.cpp src/mcdu/McduFont.cpp)
  target_include_directories(mcdu_glyphs PRIVATE src third_party)
  target_link_libraries(desktop_mcdu PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
  target_compile_definitions(desktop_mcdu PRIVATE COMPANION_TEST_FIXTURES="${CMAKE_SOURCE_DIR}/tests/fixtures")
  add_test(NAME desktop_mcdu COMMAND desktop_mcdu)
  # the FCU: its frames against the WINCTRL lists, the display encoding, what the controls do (no hardware)
  add_executable(fcu_protocol tests/fcu_protocol.cpp src/fcu/FcuProtocol.cpp src/fcu/FcuAircraft.cpp src/haptics/WinwingHid.cpp src/mcdu/McduProtocol.cpp)
  target_include_directories(fcu_protocol PRIVATE src)
  target_link_libraries(fcu_protocol PRIVATE Threads::Threads)
  add_test(NAME fcu_protocol COMMAND fcu_protocol)
  # the Saitek X52: its vendor requests, the mini stick, finding a unit in a fake sysfs, the MFD's pages (no hardware)
  add_executable(x52 tests/x52.cpp src/x52/X52Protocol.cpp src/x52/X52Pages.cpp src/fcu/FcuAircraft.cpp src/fcu/FcuProtocol.cpp)
  target_include_directories(x52 PRIVATE src)
  add_test(NAME x52 COMMAND x52)
  # the desktop FCU's sources: ping (on this machine only), voice level, sound outputs (no microphone, no sound server)
  add_executable(fcu_desktop tests/fcu_desktop.cpp src/desktop/Pinger.cpp src/desktop/VoiceLevel.cpp src/desktop/AudioControl.cpp)
  target_include_directories(fcu_desktop PRIVATE src third_party)
  target_link_libraries(fcu_desktop PRIVATE Threads::Threads)
  add_test(NAME fcu_desktop COMMAND fcu_desktop)
  # the Discord status: a flight through the tracker, and the connection against a fake Discord socket in a temporary folder
  add_executable(discord_activity tests/discord_activity.cpp src/desktop/DiscordActivity.cpp src/desktop/DiscordPresence.cpp
                 src/sim/SimBridge.cpp src/sim/SimConnectClient.cpp)
  target_include_directories(discord_activity PRIVATE src third_party)
  target_link_libraries(discord_activity PRIVATE Threads::Threads)
  add_test(NAME discord_activity COMMAND discord_activity)
  add_executable(flaps_motion tests/flaps_motion.cpp)
  target_include_directories(flaps_motion PRIVATE src)
  add_test(NAME flaps_motion COMMAND flaps_motion)
  add_executable(haptics_rules tests/haptics_rules.cpp)
  target_include_directories(haptics_rules PRIVATE src)
  add_test(NAME haptics_rules COMMAND haptics_rules)
  add_executable(curated_catalogs tests/curated_catalogs.cpp src/app/Catalog.cpp src/app/AxisTargets.cpp src/app/Profile.cpp src/input/Evdev.cpp)
  target_include_directories(curated_catalogs PRIVATE src third_party)
  add_test(NAME curated_catalogs COMMAND curated_catalogs ${CMAKE_SOURCE_DIR})
  add_executable(binding_view tests/binding_view.cpp src/app/BindingView.cpp src/app/Catalog.cpp src/app/AxisTargets.cpp src/app/Profile.cpp src/input/Evdev.cpp)
  target_include_directories(binding_view PRIVATE src third_party)
  add_test(NAME binding_view COMMAND binding_view)
  add_executable(cockpit_watch tests/cockpit_watch.cpp src/app/CockpitWatch.cpp)
  target_include_directories(cockpit_watch PRIVATE src third_party)
  add_test(NAME cockpit_watch COMMAND cockpit_watch)
  add_executable(auto_catalog tests/auto_catalog.cpp src/app/AutoCatalog.cpp src/app/SimPackages.cpp src/sim/FsArchive.cpp src/app/Catalog.cpp
                 src/app/Guide.cpp src/app/AxisTargets.cpp src/app/Profile.cpp src/input/Evdev.cpp)
  target_include_directories(auto_catalog PRIVATE src third_party)
  target_link_libraries(auto_catalog PRIVATE Threads::Threads)
  add_test(NAME auto_catalog COMMAND auto_catalog ${CMAKE_SOURCE_DIR})
  add_executable(lever_zones tests/lever_zones.cpp src/app/LeverZones.cpp src/app/Profile.cpp src/input/Evdev.cpp)
  target_include_directories(lever_zones PRIVATE src third_party)
  target_link_libraries(lever_zones PRIVATE Threads::Threads)
  add_test(NAME lever_zones COMMAND lever_zones ${CMAKE_SOURCE_DIR})
  add_executable(guide_flow tests/guide_flow.cpp src/app/Guide.cpp src/app/Keypad.cpp)
  target_include_directories(guide_flow PRIVATE src third_party)
  add_test(NAME guide_flow COMMAND guide_flow ${CMAKE_SOURCE_DIR})
  # end to end through the real binary against the mock simulator posing as the CJ4
  add_test(NAME live_controls COMMAND bash ${CMAKE_SOURCE_DIR}/tests/live_controls.sh $<TARGET_FILE:msfs-linux-companion> ${CMAKE_SOURCE_DIR})
  # Every documented command-line option must be accepted (exit code 2 = "unknown option"). Regression test for
  # a refactor that once silently dropped --config/--host/--port/--profile/--catalog/--motor-sweep.
  add_test(NAME probe_controls COMMAND python3 -I ${CMAKE_SOURCE_DIR}/tests/probe_controls.py ${CMAKE_SOURCE_DIR})
  add_test(NAME idle_cost COMMAND bash ${CMAKE_SOURCE_DIR}/tests/idle_cost.sh $<TARGET_FILE:msfs-linux-companion> ${CMAKE_SOURCE_DIR})
  add_test(NAME cli_options COMMAND bash ${CMAKE_SOURCE_DIR}/tests/cli_options.sh $<TARGET_FILE:msfs-linux-companion>
           ${CMAKE_SOURCE_DIR}/tests/fixtures/config_v1.json)
  # the example plugin and two broken ones, loaded by the real binary
  include(cmake/CompanionPlugin.cmake)
  companion_add_plugin(hello examples/plugins/hello/hello.cpp)
  companion_add_plugin(bad_api tests/bad_plugin.cpp)
  target_compile_definitions(bad_api PRIVATE BAD_API)
  companion_add_plugin(bad_load tests/bad_plugin.cpp)
  companion_add_plugin(bad_minor tests/bad_plugin.cpp)
  target_compile_definitions(bad_minor PRIVATE BAD_MINOR)
  companion_add_plugin(old_build tests/bad_plugin.cpp)
  target_compile_definitions(old_build PRIVATE OLD_BUILD)
  add_test(NAME plugins COMMAND bash ${CMAKE_SOURCE_DIR}/tests/plugins.sh $<TARGET_FILE:msfs-linux-companion> ${CMAKE_SOURCE_DIR}
           $<TARGET_FILE:hello> $<TARGET_FILE:bad_api> $<TARGET_FILE:bad_load> $<TARGET_FILE:bad_minor> $<TARGET_FILE:old_build>)
endif()
