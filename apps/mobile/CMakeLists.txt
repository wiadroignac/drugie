if(ANDROID)
  # SDLActivity loads the app as libmain.so.
  add_library(main SHARED main.cpp)
  target_link_libraries(main PRIVATE drugie_platform_sdl3)
else()
  add_executable(drugie_mobile main.cpp)
  target_link_libraries(drugie_mobile PRIVATE drugie_platform_sdl3)
  if(WIN32)
    # Copy SDL DLLs next to the exe so it runs from the build folder.
    add_custom_command(TARGET drugie_mobile POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
              $<TARGET_RUNTIME_DLLS:drugie_mobile> $<TARGET_FILE_DIR:drugie_mobile>
      COMMAND_EXPAND_LISTS)
  endif()
endif()
