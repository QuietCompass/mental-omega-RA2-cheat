cmake_minimum_required(VERSION 3.28)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

project(MentalOmegaLocalAssist VERSION 7.40.38 LANGUAGES CXX)

if(NOT MSVC)
  message(FATAL_ERROR "The injected backend requires the MSVC x86 toolchain.")
endif()
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "Configure with -A Win32. gamemd.exe is a 32-bit process.")
endif()

option(YRTR_BUILD_TEST "Build unit tests." ON)
option(YRTR_MSVC_STATIC_RUNTIME "Link static runtime libraries" ON)
option(YRTR_FORCE_DCHECK "Force enable debug check." OFF)

set(YRTR_DEPS_DIR ${CMAKE_CURRENT_SOURCE_DIR}/deps)
set(YRTR_DEPS_OUTPUT_DIR ${YRTR_DEPS_DIR}/out/${CMAKE_BUILD_TYPE})
set(YRTR_SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/src)
set(YRTR_GENERATED_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated)
configure_file(
  ${YRTR_SOURCE_DIR}/version.h.in
  ${YRTR_GENERATED_DIR}/version.h
  @ONLY
)
list(PREPEND CMAKE_PREFIX_PATH ${YRTR_DEPS_OUTPUT_DIR})
set(YRTR_BACKEND_CONFIG
    ${CMAKE_CURRENT_SOURCE_DIR}/scripts/ra2_trainer_backend_mental_omega.toml)

if(YRTR_MSVC_STATIC_RUNTIME)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
else()
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
endif()

add_compile_options(/Zc:__cplusplus /MP /utf-8 /EHsc $<$<CONFIG:Release>:/Gy> /wd4127)
add_compile_definitions(
  NOMINMAX
  _SILENCE_ALL_CXX23_DEPRECATION_WARNINGS
  $<$<CONFIG:Debug>:YRTR_DEBUG>
)
add_link_options($<$<CONFIG:Release>:/OPT:REF> $<$<CONFIG:Release>:/INCREMENTAL:NO>)

find_package(absl REQUIRED)
find_package(Microsoft.GSL REQUIRED)
find_package(tomlplusplus REQUIRED)
find_package(websocketpp REQUIRED)

set(BREAKPAD_PROJ_DIR ${YRTR_DEPS_DIR}/breakpad-2024.02.16)

set(BREAKPAD_INCLUDES
    ${BREAKPAD_PROJ_DIR}/src
    ${BREAKPAD_PROJ_DIR}/src/client/windows
)
set(BREAKPAD_SOURCES
    ${BREAKPAD_PROJ_DIR}/src/common/windows/guid_string.cc
    ${BREAKPAD_PROJ_DIR}/src/client/windows/handler/exception_handler.cc
    ${BREAKPAD_PROJ_DIR}/src/client/windows/crash_generation/client_info.cc
    ${BREAKPAD_PROJ_DIR}/src/client/windows/crash_generation/crash_generation_client.cc
    ${BREAKPAD_PROJ_DIR}/src/client/windows/crash_generation/crash_generation_server.cc
    ${BREAKPAD_PROJ_DIR}/src/client/windows/crash_generation/minidump_generator.cc
    ${YRTR_SOURCE_DIR}/base/crash_dump.cc
)
add_library(breakpad STATIC ${BREAKPAD_SOURCES})
target_include_directories(breakpad PUBLIC ${BREAKPAD_INCLUDES} ${YRTR_SOURCE_DIR})
target_compile_definitions(breakpad PRIVATE UNICODE)
target_compile_options(breakpad PRIVATE /wd4996)

add_library(yrtr_base STATIC
  ${YRTR_SOURCE_DIR}/base/debug.cc
  ${YRTR_SOURCE_DIR}/base/logging.cc
  ${YRTR_SOURCE_DIR}/base/task_queue.cc
  ${YRTR_SOURCE_DIR}/base/thread.cc
)
target_include_directories(yrtr_base
  PUBLIC $<BUILD_INTERFACE:${YRTR_DEPS_OUTPUT_DIR}/include>
  PUBLIC $<BUILD_INTERFACE:${YRTR_SOURCE_DIR}>
  PUBLIC $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(yrtr_base
  PUBLIC absl::check
  PUBLIC absl::flat_hash_map
  PUBLIC absl::flat_hash_set
  PUBLIC absl::inlined_vector
  PUBLIC absl::log
  PUBLIC absl::log_initialize
  PUBLIC absl::synchronization
)

add_library(yrtr_backend STATIC
  ${YRTR_SOURCE_DIR}/backend/config.cc
  ${YRTR_SOURCE_DIR}/backend/preferences.cc
  ${YRTR_SOURCE_DIR}/backend/features/aircraft_recall.cc
  ${YRTR_SOURCE_DIR}/backend/features/local_radar.cc
  ${YRTR_SOURCE_DIR}/backend/features/radar_map.cc
  ${YRTR_SOURCE_DIR}/backend/features/build_anywhere.cc
  ${YRTR_SOURCE_DIR}/backend/features/force_input.cc
  ${YRTR_SOURCE_DIR}/backend/features/instant_build.cc
  ${YRTR_SOURCE_DIR}/backend/features/auto_repair.cc
  ${YRTR_SOURCE_DIR}/backend/features/garrisoned_building_repair.cc
  ${YRTR_SOURCE_DIR}/backend/features/hidden_unit_display.cc
  ${YRTR_SOURCE_DIR}/backend/features/hidden_click.cc
  ${YRTR_SOURCE_DIR}/backend/features/house_control.cc
  ${YRTR_SOURCE_DIR}/backend/features/retreat_plan.cc
  ${YRTR_SOURCE_DIR}/backend/features/auto_retreat.cc
  ${YRTR_SOURCE_DIR}/backend/features/battle_warning.cc
  ${YRTR_SOURCE_DIR}/backend/features/player_funds.cc
  ${YRTR_SOURCE_DIR}/backend/features/fire_control.cc
  ${YRTR_SOURCE_DIR}/backend/features/weapon_modes.cc
  ${YRTR_SOURCE_DIR}/backend/features/weapon_selector.cc
  ${YRTR_SOURCE_DIR}/backend/features/rejoin.cc
  ${YRTR_SOURCE_DIR}/backend/features/auto_clear.cc
  ${YRTR_SOURCE_DIR}/backend/features/clearing_plan.cc
  ${YRTR_SOURCE_DIR}/backend/features/tank_spin.cc
  ${YRTR_SOURCE_DIR}/backend/features/spin_plan.cc
  ${YRTR_SOURCE_DIR}/backend/features/coast_plan.cc
  ${YRTR_SOURCE_DIR}/backend/features/square_plan.cc
  ${YRTR_SOURCE_DIR}/backend/features/coast_deployment.cc
  ${YRTR_SOURCE_DIR}/backend/features/game_overlay.cc
  ${YRTR_SOURCE_DIR}/backend/features/overlay_canvas.cc
  ${YRTR_SOURCE_DIR}/backend/features/overlay_menu.cc
  ${YRTR_SOURCE_DIR}/backend/features/inspection.cc
  ${YRTR_SOURCE_DIR}/backend/features/inspection_text.cc
  ${YRTR_SOURCE_DIR}/backend/features/fake_buildings.cc
  ${YRTR_SOURCE_DIR}/backend/features/disguise_badges.cc
  ${YRTR_SOURCE_DIR}/backend/features/pattern_plan.cc
  ${YRTR_SOURCE_DIR}/backend/features/field_assist.cc
  ${YRTR_SOURCE_DIR}/backend/features/transport_plan.cc
  ${YRTR_SOURCE_DIR}/backend/features/building_sale.cc
  ${YRTR_SOURCE_DIR}/backend/features/production_art.cc
  ${YRTR_SOURCE_DIR}/backend/features/production_icon.cc
  ${YRTR_SOURCE_DIR}/backend/features/intent_lines.cc
  ${YRTR_SOURCE_DIR}/backend/features/crate_display.cc
  ${YRTR_SOURCE_DIR}/backend/features/ballistic_display.cc
  ${YRTR_SOURCE_DIR}/backend/features/ore_display.cc
  ${YRTR_SOURCE_DIR}/backend/features/intent_painter.cc
  ${YRTR_SOURCE_DIR}/backend/features/live_inspection.cc
  ${YRTR_SOURCE_DIR}/backend/features/tech_catalog.cc
  ${YRTR_SOURCE_DIR}/backend/features/local_shroud.cc
  ${YRTR_SOURCE_DIR}/backend/features/map_boundary.cc
  ${YRTR_SOURCE_DIR}/backend/features/select_all_units.cc
  ${YRTR_SOURCE_DIR}/backend/features/unit_proxy_control.cc
  ${YRTR_SOURCE_DIR}/backend/features/technology_unlock.cc
  ${YRTR_SOURCE_DIR}/backend/hook/game_loop.cc
  ${YRTR_SOURCE_DIR}/backend/hook/hook.cc
  ${YRTR_SOURCE_DIR}/backend/hook/memory_api.cc
  ${YRTR_SOURCE_DIR}/backend/hook/trainer.cc
  ${YRTR_SOURCE_DIR}/protocol/server.cc
)
target_include_directories(yrtr_backend
  PUBLIC $<BUILD_INTERFACE:${YRTR_DEPS_OUTPUT_DIR}/include>
  PUBLIC $<BUILD_INTERFACE:${YRTR_DEPS_OUTPUT_DIR}/include/boost>
  PUBLIC $<BUILD_INTERFACE:${YRTR_DEPS_DIR}/YRpp>
  PUBLIC $<BUILD_INTERFACE:${YRTR_SOURCE_DIR}>
  PUBLIC $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_compile_options(yrtr_backend PRIVATE /W4 $<$<CONFIG:Debug>:/WX> /wd4740)
target_link_libraries(yrtr_backend
  PRIVATE yrtr_base
  PRIVATE tomlplusplus::tomlplusplus
  PRIVATE comctl32
  PRIVATE gdi32
  PRIVATE imm32
  PRIVATE user32
  PRIVATE winmm
)

add_library(ra2_trainer_backend SHARED ${YRTR_SOURCE_DIR}/backend/lib/dllmain.cc)
target_include_directories(ra2_trainer_backend PRIVATE ${YRTR_GENERATED_DIR})
target_compile_options(ra2_trainer_backend PRIVATE /W4 $<$<CONFIG:Debug>:/WX>)
target_link_libraries(ra2_trainer_backend
  PRIVATE yrtr_backend
  PRIVATE absl::failure_signal_handler
)

set(EXE_OUTPUT_DIR ${CMAKE_BINARY_DIR})
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${EXE_OUTPUT_DIR})
add_custom_command(TARGET ra2_trainer_backend POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy
  ${YRTR_BACKEND_CONFIG}
  $<TARGET_FILE_DIR:ra2_trainer_backend>/ra2_trainer_backend.toml
)

if (YRTR_BUILD_TEST)
  add_executable(test_local_hooks
    ${YRTR_SOURCE_DIR}/backend/bin/test_local_hooks.cc
    ${YRTR_SOURCE_DIR}/backend/features/weapon_selector.cc
    ${YRTR_SOURCE_DIR}/backend/features/air_ground.cc
    ${YRTR_SOURCE_DIR}/backend/features/air_plan.cc
    ${YRTR_SOURCE_DIR}/backend/features/instant_build.cc
    ${YRTR_SOURCE_DIR}/backend/features/garrisoned_building_repair.cc
    ${YRTR_SOURCE_DIR}/backend/features/build_anywhere.cc
    ${YRTR_SOURCE_DIR}/backend/features/hidden_unit_display.cc
    ${YRTR_SOURCE_DIR}/backend/features/hidden_click.cc
    ${YRTR_SOURCE_DIR}/backend/features/local_shroud.cc
    ${YRTR_SOURCE_DIR}/backend/features/unit_proxy_control.cc
    ${YRTR_SOURCE_DIR}/backend/hook/memory_api.cc)
  target_compile_definitions(test_local_hooks PRIVATE YRTR_INERT_HOOK_TEST)
  target_compile_options(test_local_hooks PRIVATE /wd4740)
  target_link_libraries(test_local_hooks PRIVATE yrtr_base yrtr_backend)

  add_executable(test_spin
    ${YRTR_SOURCE_DIR}/backend/bin/test_spin.cc
    ${YRTR_SOURCE_DIR}/backend/features/spin_plan.cc)
  target_include_directories(test_spin PRIVATE ${YRTR_SOURCE_DIR})

  add_executable(test_clearing
    ${YRTR_SOURCE_DIR}/backend/bin/test_clearing.cc
    ${YRTR_SOURCE_DIR}/backend/features/clearing_plan.cc)
  target_include_directories(test_clearing PRIVATE ${YRTR_SOURCE_DIR})

  add_executable(test_retreat
    ${YRTR_SOURCE_DIR}/backend/bin/test_retreat.cc
    ${YRTR_SOURCE_DIR}/backend/features/retreat_plan.cc)
  target_include_directories(test_retreat PRIVATE ${YRTR_SOURCE_DIR})

  foreach(feature IN ITEMS battle_warning fire_control rejoin player_funds weapon_modes)
    add_executable(test_${feature} ${YRTR_SOURCE_DIR}/backend/bin/test_${feature}.cc)
    target_include_directories(test_${feature} PRIVATE ${YRTR_SOURCE_DIR})
  endforeach()

  target_sources(test_fire_control PRIVATE
    ${YRTR_SOURCE_DIR}/backend/features/retreat_plan.cc
    ${YRTR_SOURCE_DIR}/backend/features/clearing_plan.cc)

  add_executable(test_support
    ${YRTR_SOURCE_DIR}/backend/bin/test_support.cc
    ${YRTR_SOURCE_DIR}/backend/features/transport_plan.cc
    ${YRTR_SOURCE_DIR}/backend/features/retreat_plan.cc)
  target_include_directories(test_support PRIVATE ${YRTR_SOURCE_DIR})

  add_executable(test_square
    ${YRTR_SOURCE_DIR}/backend/bin/test_square.cc
    ${YRTR_SOURCE_DIR}/backend/features/square_plan.cc)
  target_include_directories(test_square PRIVATE ${YRTR_SOURCE_DIR})

  add_executable(test_coast
    ${YRTR_SOURCE_DIR}/backend/bin/test_coast.cc
    ${YRTR_SOURCE_DIR}/backend/features/coast_plan.cc)
  target_include_directories(test_coast PRIVATE ${YRTR_SOURCE_DIR})

  add_executable(test_preferences ${YRTR_SOURCE_DIR}/backend/bin/test_preferences.cc)
  target_link_libraries(test_preferences PRIVATE yrtr_base yrtr_backend)

  add_executable(test_json ${YRTR_SOURCE_DIR}/protocol/test_json.cc)
  target_link_libraries(test_json PRIVATE yrtr_base yrtr_backend)

  add_executable(test_inspection_server
    ${YRTR_SOURCE_DIR}/protocol/test_inspection_server.cc)
  target_link_libraries(test_inspection_server PRIVATE yrtr_base yrtr_backend)

  add_executable(test_config
    ${YRTR_SOURCE_DIR}/backend/bin/test_config.cc
    ${YRTR_SOURCE_DIR}/backend/config.cc
  )
  target_link_libraries(test_config
    PRIVATE yrtr_base
    PRIVATE tomlplusplus::tomlplusplus
  )
endif()
