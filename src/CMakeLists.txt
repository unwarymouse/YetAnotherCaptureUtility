add_library(yavcu_core STATIC
  core/spsc_queue.h
  core/frame_message.h
  core/clock.h
  core/geometry.h core/geometry.cpp
  core/frame_stats.h core/frame_stats.cpp
  core/gap_estimator.h core/gap_estimator.cpp
  core/capture_text.h core/capture_text.cpp
  core/capture_defaults.h core/capture_defaults.cpp
  core/check_rules.h core/check_rules.cpp
  core/settings.h core/settings.cpp
  core/display_choice.h core/display_choice.cpp
  core/framegen.h core/framegen.cpp
  core/adaptive.h core/adaptive.cpp
  core/crop.h core/crop.cpp
  core/scaling.h core/scaling.cpp
  core/screenshot.h core/screenshot.cpp
  core/status_text.h core/status_text.cpp
  core/pace_trace.h core/pace_trace.cpp
  core/pace_catch_up.h core/pace_catch_up.cpp
  core/sound_device.h core/sound_device.cpp
  core/sync_tone.h core/sync_tone.cpp
  core/sync_test.h core/sync_test.cpp
  core/shader_cache_format.h core/shader_cache_format.cpp
  core/frame_limit.h core/frame_limit.cpp
  core/plugin_list.h core/plugin_list.cpp
  core/filter_rules.h core/filter_rules.cpp)
target_include_directories(yavcu_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(yavcu_core PUBLIC Qt6::Core)
yavcu_common(yavcu_core)
add_library(yavcu_engine STATIC
  engine/obs_log.h engine/obs_log.cpp
  engine/test_pattern.h engine/test_pattern.cpp
  engine/engine.h engine/engine.cpp
  engine/frame_tap.h engine/frame_tap.cpp
  engine/loopback_capture.h engine/loopback_capture.cpp
  engine/win_file.h engine/win_file.cpp
  engine/plugin_loader.h engine/plugin_loader.cpp
  engine/filter_file.h engine/filter_file.cpp
  engine/filter_chain.h engine/filter_chain.cpp)
target_link_libraries(yavcu_engine PUBLIC yavcu_core PRIVATE OBS::libobs d3d11 dxgi ole32 advapi32)
yavcu_common(yavcu_engine)
set(AMF_ROOT "${CMAKE_SOURCE_DIR}/third_party/amf/amf" CACHE PATH "The 'amf' folder of the AMF SDK")
if(NOT EXISTS "${AMF_ROOT}/public/include/components/FRC.h")
  message(FATAL_ERROR "AMF headers not found under ${AMF_ROOT}. Run scripts/fetch-amf.ps1 first.")
endif()
add_library(yavcu_output STATIC
  output/presenter.h
  output/d3d11_presenter.h output/d3d11_presenter.cpp
  output/shader_compile.h output/shader_compile.cpp
  output/shader_cache.h output/shader_cache.cpp
  output/compile_ahead.h output/compile_ahead.cpp
  output/scaling_hlsl.h
  output/scaling_chain.h output/scaling_chain.cpp
  output/scaling_amd.cpp output/scaling_nis_sgsr.cpp output/scaling_anime4k.cpp output/scaling_xbr.cpp
  output/frame_generator.h output/frame_generator.cpp output/frame_generator_hlsl.h output/frame_generator_hlsl.cpp
  output/repeat_detector.h output/repeat_detector.cpp
  output/monitor.h output/monitor.cpp
  output/output_stage.h output/output_stage.cpp
  output/amf_frc.h output/amf_frc.cpp)
target_link_libraries(yavcu_output PUBLIC yavcu_core PRIVATE d3d11 dxgi d3dcompiler version)
target_include_directories(yavcu_output PRIVATE "${AMF_ROOT}")
target_include_directories(yavcu_output PRIVATE "${CMAKE_SOURCE_DIR}/third_party/nvidia-image-scaling")
yavcu_common(yavcu_output)

# The third-party shader files of the scaling filters, built into yavcu.exe as RCDATA resources (the scaling chain
# loads them by name). Under the Visual Studio generator it is MSBuild's own dependency tracking that rebuilds the
# resources and links yavcu.exe again after a change of one of these files: the resource compiler (rc.exe) reads them
# as the RCDATA entries of scaling_shaders.rc, and MSBuild lists what it read. The OBJECT_DEPENDS property below
# is not what does it here (the Visual Studio generator leaves it out of the project; Ninja and Makefile generators use it).
set(YAVCU_ROOT "${CMAKE_SOURCE_DIR}")
set(YAVCU_SCALING_SHADER_FILES
  "${CMAKE_SOURCE_DIR}/third_party/fidelityfx-fsr/ffx_a.h"
  "${CMAKE_SOURCE_DIR}/third_party/fidelityfx-fsr/ffx_fsr1.h"
  "${CMAKE_SOURCE_DIR}/third_party/fidelityfx-cas/ffx_a.h"
  "${CMAKE_SOURCE_DIR}/third_party/fidelityfx-cas/ffx_cas.h"
  "${CMAKE_SOURCE_DIR}/third_party/nvidia-image-scaling/NIS_Main.hlsl"
  "${CMAKE_SOURCE_DIR}/third_party/nvidia-image-scaling/NIS_Scaler.h"
  "${CMAKE_SOURCE_DIR}/third_party/snapdragon-gsr/sgsr1_mobile.h"
  "${CMAKE_SOURCE_DIR}/third_party/anime4k/Anime4K_Upscale_CNN_x2_M.hlsl"
  "${CMAKE_SOURCE_DIR}/third_party/xbr/xbr_lv2_2x.hlsl")
configure_file(app/scaling_shaders.rc.in "${CMAKE_CURRENT_BINARY_DIR}/scaling_shaders.rc" @ONLY)
set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/scaling_shaders.rc" PROPERTIES
  OBJECT_DEPENDS "${YAVCU_SCALING_SHADER_FILES}")

add_executable(yavcu
  app/main.cpp
  app/capture_choice.h app/capture_choice.cpp
  app/viewer.h app/viewer.cpp
  app/first_run_check.h app/first_run_check.cpp
  app/foreground_watch.h app/foreground_watch.cpp
  app/check_harness.h app/check_harness.cpp
  app/plugin_start.h app/plugin_start.cpp app/plugin_check.h app/plugin_check.cpp
  app/filter_start.h app/filter_start.cpp app/filter_check.h app/filter_check.cpp
  app/selftest.h app/selftest.cpp
  app/selftest_common.h app/selftest_scaling.h app/selftest_scaling.cpp app/selftest_scaling_bench.cpp
  app/selftest_framegen.h app/selftest_framegen.cpp app/selftest_adaptive.h app/selftest_adaptive.cpp
  app/selftest_limit.h app/selftest_limit.cpp
  app/selftest_preview.h app/selftest_preview.cpp
  app/selftest_sync.h app/selftest_sync.cpp
  app/selftest_shader_cache.h app/selftest_shader_cache.cpp
  app/ui_check.h app/ui_check.cpp
  app/ui_check_sections.h app/ui_check_window.cpp app/ui_check_audio.cpp app/ui_check_dialog.cpp app/ui_check_live.cpp
  app/ui_check_theme.cpp app/ui_check_framegen.cpp app/ui_check_limit.cpp app/ui_check_video.cpp app/ui_check_status.cpp
  app/ui_check_scaling.cpp app/ui_check_adaptive.cpp app/ui_check_multipliers.cpp app/ui_check_screenshots.cpp app/ui_check_volume.cpp
  app/ui_check_sync.cpp app/ui_check_preview.cpp app/ui_check_plugins.cpp
  ui/theme.h ui/theme.cpp
  ui/video_widget.h ui/video_widget.cpp
  ui/flow_layout.h ui/flow_layout.cpp
  ui/main_window.h ui/main_window.cpp ui/main_window_menus.cpp ui/main_window_status.cpp ui/main_window_video.cpp
  ui/main_window_screenshots.cpp ui/main_window_checks.cpp ui/main_window_notices.cpp ui/main_window_audio.cpp
  ui/volume_control.h ui/volume_control.cpp
  ui/video_menu.h ui/video_menu.cpp ui/window_shared.h ui/window_shared.cpp
  ui/preview_window.h ui/preview_window.cpp
  ui/device_dialog.h ui/device_dialog.cpp
  ui/sync_offset_dialog.h ui/sync_offset_dialog.cpp
  ui/crop_dialog.h ui/crop_dialog.cpp
  ui/sharpness_dialog.h ui/sharpness_dialog.cpp ui/scale_factor_dialog.h ui/scale_factor_dialog.cpp
  ui/target_frame_rate_dialog.h ui/target_frame_rate_dialog.cpp
  ui/frame_rate_limit_dialog.h ui/frame_rate_limit_dialog.cpp
  ui/plugins_dialog.h ui/plugins_dialog.cpp
  ui/settings_dialog.h ui/settings_dialog.cpp ui/key_capture_dialog.h ui/key_capture_dialog.cpp
  "${CMAKE_CURRENT_BINARY_DIR}/scaling_shaders.rc")
target_link_libraries(yavcu PRIVATE yavcu_core yavcu_engine yavcu_output Qt6::Widgets shell32 ole32 uuid dwmapi d3d11 d3dcompiler)
set_target_properties(yavcu PROPERTIES AUTOMOC ON)
# A GUI program whose entry point is the ordinary main().
target_link_options(yavcu PRIVATE /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup)
yavcu_common(yavcu)
set_target_properties(yavcu PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO "${YAVCU_DIST}/bin/64bit")
# The licences of the third-party shader code built into yavcu.exe, beside it.
add_custom_command(TARGET yavcu POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory "${YAVCU_DIST}/bin/64bit/third-party-licences"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/third_party/fidelityfx-fsr/license.txt"
          "${YAVCU_DIST}/bin/64bit/third-party-licences/fidelityfx-fsr.txt"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/third_party/fidelityfx-cas/LICENSE.txt"
          "${YAVCU_DIST}/bin/64bit/third-party-licences/fidelityfx-cas.txt"
  VERBATIM)
# AMD's licence files do not carry the second copyright notice (Michal Drobot, MIT licence) that the header ffx_a.h of each
# FidelityFX set carries at its top; the headers are copied as they are, under a name that says what they are.
add_custom_command(TARGET yavcu POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/third_party/fidelityfx-fsr/ffx_a.h"
          "${YAVCU_DIST}/bin/64bit/third-party-licences/fidelityfx-fsr-ffx_a-header.txt"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/third_party/fidelityfx-cas/ffx_a.h"
          "${YAVCU_DIST}/bin/64bit/third-party-licences/fidelityfx-cas-ffx_a-header.txt"
  VERBATIM)
add_custom_command(TARGET yavcu POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/third_party/nvidia-image-scaling/licence.txt"
          "${YAVCU_DIST}/bin/64bit/third-party-licences/nvidia-image-scaling.txt"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/third_party/snapdragon-gsr/LICENSE"
          "${YAVCU_DIST}/bin/64bit/third-party-licences/snapdragon-gsr.txt"
  VERBATIM)
add_custom_command(TARGET yavcu POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/third_party/anime4k/LICENSE"
          "${YAVCU_DIST}/bin/64bit/third-party-licences/anime4k.txt"
  VERBATIM)
add_custom_command(TARGET yavcu POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/third_party/xbr/xbr-lv2-standalone.slang"
          "${YAVCU_DIST}/bin/64bit/third-party-licences/xbr.txt"
  VERBATIM)
