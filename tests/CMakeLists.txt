add_executable(yavcu_tests
  main.cpp check.h
  test_spsc_queue.cpp
  test_geometry.cpp
  test_frame_stats.cpp
  test_capture_text.cpp
  test_capture_defaults.cpp
  test_settings.cpp)
target_link_libraries(yavcu_tests PRIVATE yavcu_core)
yavcu_common(yavcu_tests)
add_test(NAME unit COMMAND yavcu_tests)
set_tests_properties(unit PROPERTIES
  ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${YAVCU_DIST}/bin/64bit")
