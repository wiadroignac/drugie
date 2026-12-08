# Presentation logic: screens, overlays, navigation. Uses core + ui only,
# so the same code can drive the mobile app and the future desktop app.
add_library(drugie_app STATIC
  src/App.cpp
  src/CalendarScreen.cpp
  src/CanvasLayout.cpp
  src/CanvasScreen.cpp
  src/DeadlinesScreen.cpp
  src/EventLane.cpp
  src/FractalLayout.cpp
  src/ObjectScreen.cpp
  src/Overlays.cpp
  src/Theme.cpp
  src/Widgets.cpp
  src/TimelineScreen.cpp
  src/TimetableScreen.cpp
  src/DemoData.cpp
)
target_include_directories(drugie_app PUBLIC include)
target_link_libraries(drugie_app PUBLIC drugie_core drugie_ui)
