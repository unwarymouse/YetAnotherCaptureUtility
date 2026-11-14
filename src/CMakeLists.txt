add_library(yavcu_core STATIC
  core/spsc_queue.h
  core/frame_message.h
  core/clock.h
  core/geometry.h core/geometry.cpp
  core/frame_stats.h core/frame_stats.cpp
  core/capture_text.h core/capture_text.cpp
  core/capture_defaults.h core/capture_defaults.cpp
  core/settings.h core/settings.cpp)
target_include_directories(yavcu_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(yavcu_core PUBLIC Qt6::Core)
yavcu_common(yavcu_core)
add_library(yavcu_engine STATIC
  engine/obs_log.h engine/obs_log.cpp
  engine/test_pattern.h engine/test_pattern.cpp
  engine/engine.h engine/engine.cpp
  engine/frame_tap.h engine/frame_tap.cpp)
target_link_libraries(yavcu_engine PUBLIC yavcu_core PRIVATE OBS::libobs d3d11 dxgi)
yavcu_common(yavcu_engine)
