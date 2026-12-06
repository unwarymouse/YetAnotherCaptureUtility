add_executable(yavcu_tests
  main.cpp check.h
  test_spsc_queue.cpp
  test_gap_estimator.cpp
  test_geometry.cpp
  test_frame_stats.cpp
  test_capture_text.cpp
  test_capture_defaults.cpp
  test_check_rules.cpp
  test_sound_device.cpp
  test_settings.cpp
  test_display_choice.cpp
  test_framegen.cpp
  test_generator_quality.cpp
  test_gpu_choice.cpp
  test_profiles.cpp
  test_profile_files.cpp
  test_adaptive.cpp
  test_crop.cpp
  test_scaling.cpp
  test_screenshot.cpp
  test_status_text.cpp
  test_pace_trace.cpp
  test_pace_catch_up.cpp
  test_sync_tone.cpp
  test_sync_test.cpp
  test_shader_cache_format.cpp
  test_frame_limit.cpp
  test_plugin_list.cpp
  test_filter_rules.cpp
  test_filter_file.cpp
  test_effect_compiler.cpp
  test_effect_settings.cpp
  test_renderer.cpp
  test_window_match.cpp
  test_deinterlace.cpp
  test_picture_click.cpp
  test_record_presets.cpp)
# yavcu_engine for the filters.json module (plan 15), which uses libobs's obs_data; the engine is not started.
target_link_libraries(yavcu_tests PRIVATE yavcu_core yavcu_engine)
yavcu_common(yavcu_tests)
# Plan 24: the program's own ReShade test shaders (tests/reshade), compiled by the unit tests.
target_compile_definitions(yavcu_tests PRIVATE YAVCU_RESHADE_TESTS="${CMAKE_SOURCE_DIR}/tests/reshade")
add_test(NAME unit COMMAND yavcu_tests)
set_tests_properties(unit PROPERTIES
  TIMEOUT 60
  ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${YAVCU_DIST}/bin/64bit")
add_executable(yavcu_engine_check engine_check.cpp engine_check_common.h engine_check_reshade.h engine_check_reshade.cpp engine_check_deinterlace.h engine_check_deinterlace.cpp)
target_link_libraries(yavcu_engine_check PRIVATE yavcu_engine Qt6::Gui d3d11 dxgi)
target_compile_definitions(yavcu_engine_check PRIVATE YAVCU_RESHADE_TESTS="${CMAKE_SOURCE_DIR}/tests/reshade")
yavcu_common(yavcu_engine_check)
set_target_properties(yavcu_engine_check PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO "${YAVCU_DIST}/bin/64bit")
# Plan 22: the engine check's game, a Direct3D 11 window for game capture to hook. It stays in the build tree (never in dist); the
# check is given its path.
add_executable(yavcu_game_target game_capture_target.cpp)
target_link_libraries(yavcu_game_target PRIVATE d3d11 dxgi)
yavcu_common(yavcu_game_target)
add_dependencies(yavcu_engine_check yavcu_game_target)
add_test(NAME engine COMMAND yavcu_engine_check --game-target "$<TARGET_FILE:yavcu_game_target>"
  WORKING_DIRECTORY "${YAVCU_DIST}/bin/64bit")
set_tests_properties(engine PROPERTIES TIMEOUT 120)
# Plan 27: OBS's encoder plugins and the recording canvas; the later tasks add the recordings, whose files ffprobe (from the OBS
# dependency pack) reads. The newest pack's folder is found by its name.
file(GLOB _ffprobe_candidates "${CMAKE_SOURCE_DIR}/obs-studio/.deps/obs-deps-20*-x64/bin/ffprobe.exe")
list(SORT _ffprobe_candidates)
list(POP_BACK _ffprobe_candidates _ffprobe)
add_executable(yavcu_record_check record_check.cpp)
target_link_libraries(yavcu_record_check PRIVATE yavcu_engine Qt6::Gui d3d11 dxgi)
yavcu_common(yavcu_record_check)
set_target_properties(yavcu_record_check PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO "${YAVCU_DIST}/bin/64bit")
target_compile_definitions(yavcu_record_check PRIVATE YAVCU_FFPROBE="${_ffprobe}")
add_test(NAME record COMMAND yavcu_record_check "${CMAKE_BINARY_DIR}/record-check-report.txt"
  WORKING_DIRECTORY "${YAVCU_DIST}/bin/64bit")
set_tests_properties(record PROPERTIES TIMEOUT 120)
add_test(NAME selftest
  COMMAND yavcu --selftest "${CMAKE_BINARY_DIR}/selftest-report.txt"
  WORKING_DIRECTORY "${YAVCU_DIST}/bin/64bit")
# 240 s: plan 10's sync section added about 14 s, so the self-test took about 148 to 159 s when the machine was quiet (it prints its time); under load (plan 19's
# runs: WSL's vmmem running) the three self-test entries took 195 to 203 s of the 240 s, `selftest-d3d10` 201.6 s; plan 9's x3 and x4
# scenarios had made it about 140 s and plan 8's 100 to 115 s.
set_tests_properties(selftest PROPERTIES TIMEOUT 240)
# Plan 16: the self-test again with every output stage on Direct3D 12 (the benches on devices of their own are left out, and the
# renderer fallback section runs). About as long as the self-test less its two benches.
add_test(NAME selftest-d3d12
  COMMAND yavcu --selftest "${CMAKE_BINARY_DIR}/selftest-d3d12-report.txt" --renderer d3d12
  WORKING_DIRECTORY "${YAVCU_DIST}/bin/64bit")
set_tests_properties(selftest-d3d12 PROPERTIES TIMEOUT 240)
# Plan 19: the self-test with every output stage on Direct3D 10 (the benches on devices of their own left out; the fallback
# section's device case runs).
add_test(NAME selftest-d3d10
  COMMAND yavcu --selftest "${CMAKE_BINARY_DIR}/selftest-d3d10-report.txt" --renderer d3d10
  WORKING_DIRECTORY "${YAVCU_DIST}/bin/64bit")
set_tests_properties(selftest-d3d10 PROPERTIES TIMEOUT 240)
add_test(NAME ui
  COMMAND yavcu --ui-check "${CMAKE_BINARY_DIR}/ui-check-report.txt" "${CMAKE_BINARY_DIR}/test-plugins"
          --game-target "$<TARGET_FILE:yavcu_game_target>"
  WORKING_DIRECTORY "${YAVCU_DIST}/bin/64bit")
# 360 s: plan 16's Renderer section added about 22 s, so the ui check took about 233 s of the 300 s limit before (plan 9's x3 and x4
# section had made the limit 300 s: it starts the generator once more, about 7 s, and runs it about 10 s, and its restored-window
# check opens three windows; the ui check took 211 s of 240 on the merged master of plan 8).
set_tests_properties(ui PROPERTIES TIMEOUT 360)
add_test(NAME plugins
  COMMAND yavcu --plugin-check "${CMAKE_BINARY_DIR}/plugin-check-report.txt" "${CMAKE_BINARY_DIR}/test-plugins"
  WORKING_DIRECTORY "${YAVCU_DIST}/bin/64bit")
# Five starts of the engine as a child process; all five take about 1 to 2 s in all. The limit stays at 120 s.
set_tests_properties(plugins PROPERTIES TIMEOUT 120)
add_test(NAME filters
  COMMAND yavcu --filter-check "${CMAKE_BINARY_DIR}/filter-check-report.txt" "${CMAKE_BINARY_DIR}/test-plugins"
  WORKING_DIRECTORY "${YAVCU_DIST}/bin/64bit")
# Seven starts of the engine as a child process, each with the test plugins, the saved filters and the test pattern.
set_tests_properties(filters PROPERTIES TIMEOUT 120)
add_executable(yavcu_frc_check frc_check.cpp)
target_link_libraries(yavcu_frc_check PRIVATE yavcu_output d3d11 dxgi)
yavcu_common(yavcu_frc_check)
add_test(NAME frc COMMAND yavcu_frc_check)
set_tests_properties(frc PROPERTIES TIMEOUT 120)
add_subdirectory(test_plugins)
