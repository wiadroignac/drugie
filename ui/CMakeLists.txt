# Platform-independent UI primitives: geometry, input events, gestures,
# the abstract Renderer interface and text layout. No SDL here.
add_library(drugie_ui STATIC
  src/Gestures.cpp
  src/TextLayout.cpp
  src/Utf8.cpp
)
target_include_directories(drugie_ui PUBLIC include)
