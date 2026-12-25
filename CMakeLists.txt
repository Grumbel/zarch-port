# SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later

cmake_minimum_required(VERSION 3.16)
project(zarch VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

include(CTest)
include(GNUInstallDirs)
find_package(SDL3 REQUIRED CONFIG)

add_library(acorn STATIC
  src/arm/cpu.cpp
  src/acorn/adfs.cpp
  src/acorn/machine.cpp
  src/acorn/sound.cpp
  src/acorn/vdu.cpp)
target_include_directories(acorn PUBLIC src)
target_compile_options(acorn PRIVATE -Wall -Wextra)

add_library(game STATIC
  src/game/capture.cpp
  src/game/pad.cpp
  src/game/scene.cpp
  src/render/mesh.cpp)
target_compile_options(game PRIVATE -Wall -Wextra)
target_link_libraries(game PUBLIC acorn)

add_executable(zarch
  src/main.cpp
  src/render/renderer.cpp)
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
  pkg_check_modules(XR QUIET IMPORTED_TARGET openxr gl egl)
endif()
option(ZARCH_OPENXR "VR headsets through OpenXR" ${XR_FOUND})
if(ZARCH_OPENXR)
  find_package(X11 REQUIRED)
  if(NOT XR_FOUND)
    message(FATAL_ERROR "VR needs the pkg-config packages openxr, gl and egl")
  endif()
  target_sources(zarch PRIVATE src/vr/session.cpp)
  target_link_libraries(zarch PRIVATE PkgConfig::XR X11::X11 ${CMAKE_DL_LIBS})
else()
  target_sources(zarch PRIVATE src/vr/none.cpp)
endif()
target_compile_options(zarch PRIVATE -Wall -Wextra)
target_link_libraries(zarch PRIVATE game SDL3::SDL3)

install(TARGETS zarch DESTINATION ${CMAKE_INSTALL_BINDIR})

if(BUILD_TESTING)
  add_executable(cpu_test tests/cpu_test.cpp)
  target_link_libraries(cpu_test PRIVATE acorn)
  add_test(NAME cpu COMMAND cpu_test)

  add_executable(gamepad_test tests/gamepad_test.cpp)
  target_link_libraries(gamepad_test PRIVATE game SDL3::SDL3)
  add_test(NAME gamepad COMMAND gamepad_test)

  add_executable(scene_test tests/scene_test.cpp)
  target_link_libraries(scene_test PRIVATE game)
  add_test(NAME scene COMMAND scene_test)

  if(ZARCH_OPENXR)
    add_executable(pose_test tests/pose_test.cpp)
    target_link_libraries(pose_test PRIVATE game PkgConfig::XR)
    add_test(NAME pose COMMAND pose_test)
  endif()

  # Compares random instructions with Unicorn (QEMU): build/cpu_fuzz [COUNT]
  find_path(UNICORN_INCLUDE unicorn/unicorn.h)
  find_library(UNICORN_LIBRARY unicorn)
  if(UNICORN_INCLUDE AND UNICORN_LIBRARY)
    add_executable(cpu_fuzz tests/cpu_fuzz.cpp)
    target_include_directories(cpu_fuzz PRIVATE ${UNICORN_INCLUDE})
    target_link_libraries(cpu_fuzz PRIVATE acorn ${UNICORN_LIBRARY})
    add_test(NAME cpu_fuzz COMMAND cpu_fuzz)
  endif()
endif()
