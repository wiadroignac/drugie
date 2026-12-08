add_executable(drugie_core_tests
  main.cpp
  test_nesting.cpp
  test_document.cpp
  test_links.cpp
  test_serialization.cpp
  test_app.cpp
  test_layout.cpp
  test_views.cpp
)
target_link_libraries(drugie_core_tests PRIVATE drugie_core drugie_app)
add_test(NAME drugie_core_tests COMMAND drugie_core_tests)
