# SDL3 backend: implements the ui:: abstractions (Renderer, TextInputService),
# translates SDL events (touch, mouse, keyboard, lifecycle) and stores files.
if(NOT TARGET SDL3::SDL3)
  find_package(SDL3 REQUIRED CONFIG)
endif()
if(NOT TARGET SDL3_ttf::SDL3_ttf)
  find_package(SDL3_ttf REQUIRED CONFIG)
endif()

add_library(drugie_platform_sdl3 STATIC
  src/SdlCalendar.cpp
  src/SdlRenderer.cpp
  src/SdlPlatform.cpp
  src/SdlStorage.cpp
)
target_include_directories(drugie_platform_sdl3 PUBLIC include)
target_link_libraries(drugie_platform_sdl3 PUBLIC drugie_app SDL3::SDL3 SDL3_ttf::SDL3_ttf)
