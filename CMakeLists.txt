cmake_minimum_required(VERSION 3.22)
project(drugie VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(DRUGIE_BUILD_TESTS "Build core unit tests (no SDL required)" ON)
option(DRUGIE_BUILD_MOBILE "Build the SDL3 mobile app" ON)

if(MSVC)
  add_compile_options(/W4 /utf-8)
else()
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

# Layers (each one depends only on the layers listed before it):
#   core      - data model, nesting rules, links, JSON serialization (pure C++)
#   ui        - geometry, input events, gestures, abstract Renderer (pure C++)
#   app       - screens / controllers built on core + ui (pure C++)
#   platform  - SDL3 implementation of the ui abstractions
#   apps/*    - executables (mobile now, desktop later)
add_subdirectory(core)
add_subdirectory(ui)
add_subdirectory(app)

if(DRUGIE_BUILD_MOBILE)
  add_subdirectory(platform/sdl3)
  add_subdirectory(apps/mobile)
endif()

if(DRUGIE_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
