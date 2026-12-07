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
  core/window_match.h core/window_match.cpp
  core/settings.h core/settings.cpp
  core/display_choice.h core/display_choice.cpp
  core/framegen.h core/framegen.cpp
  core/generator_quality.h core/generator_quality.cpp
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
  core/filter_rules.h core/filter_rules.cpp
  core/renderer.h core/renderer.cpp
  core/gpu_choice.h core/gpu_choice.cpp
  core/profiles.h core/profiles.cpp
  core/profile_files.h core/profile_files.cpp
  core/foreground_guard.h core/foreground_guard.cpp
  core/deinterlace.h core/deinterlace.cpp
  core/picture_click.h core/picture_click.cpp
  core/record_presets.h core/record_presets.cpp)
target_include_directories(yavcu_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(yavcu_core PUBLIC Qt6::Core)
yavcu_common(yavcu_core)
add_library(yavcu_engine STATIC
  engine/obs_log.h engine/obs_log.cpp
  engine/test_pattern.h engine/test_pattern.cpp
  engine/engine.h engine/engine.cpp
  engine/adapters.h engine/adapters.cpp
  engine/frame_tap.h engine/frame_tap.cpp
  engine/loopback_capture.h engine/loopback_capture.cpp
  engine/check_silence.h engine/check_silence.cpp
  engine/win_file.h engine/win_file.cpp
  engine/plugin_loader.h engine/plugin_loader.cpp
  engine/filter_file.h engine/filter_file.cpp
  engine/filter_chain.h engine/filter_chain.cpp
  engine/window_list.h engine/window_list.cpp
  engine/window_capture.h engine/window_capture.cpp
  engine/recorder.h engine/recorder.cpp
  engine/record_audio.h engine/record_audio.cpp
  engine/ffprobe.h engine/ffprobe.cpp
  reshade/reshade_filter.h reshade/reshade_filter.cpp)
target_link_libraries(yavcu_engine PUBLIC yavcu_core yavcu_reshade PRIVATE OBS::libobs d3d11 d3dcompiler dxgi ole32 advapi32 dwmapi shell32 uuid)
yavcu_common(yavcu_engine)
# ReShade's effect compiler (plan 24): third_party/reshadefx, ReShade v6.8.0's preprocessor, lexer, parser, symbol table and HLSL
# code generator, compiled as they are (BSD-3-Clause) with ReShade's own language standard (C++17, as ReShadeFX.vcxproj builds
# them) at warning level 3 (the program's /W4 is for its own code). SYSTEM: their headers raise no warning in the program's files.
set(RESHADEFX_ROOT "${CMAKE_SOURCE_DIR}/third_party/reshadefx")
add_library(reshadefx STATIC
  "${RESHADEFX_ROOT}/effect_codegen_hlsl.cpp"
  "${RESHADEFX_ROOT}/effect_expression.cpp"
  "${RESHADEFX_ROOT}/effect_lexer.cpp"
  "${RESHADEFX_ROOT}/effect_parser_exp.cpp"
  "${RESHADEFX_ROOT}/effect_parser_stmt.cpp"
  "${RESHADEFX_ROOT}/effect_preprocessor.cpp"
  "${RESHADEFX_ROOT}/effect_symbol_table.cpp")
target_include_directories(reshadefx SYSTEM PUBLIC "${RESHADEFX_ROOT}")
target_compile_options(reshadefx PRIVATE /W3 /utf-8)
target_compile_definitions(reshadefx PRIVATE NOMINMAX UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
set_target_properties(reshadefx PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
# The program's ReShade code (plan 24) without libobs: the effect compiler, the settings mapping and the runtime on a Direct3D 11
# device. The libobs filter (reshade/reshade_filter.cpp) is in yavcu_engine.
add_library(yavcu_reshade STATIC
  reshade/effect_compiler.h reshade/effect_compiler.cpp
  reshade/effect_settings.h reshade/effect_settings.cpp
  reshade/effect_runtime.h reshade/effect_runtime.cpp)
target_link_libraries(yavcu_reshade PUBLIC yavcu_core reshadefx Qt6::Gui PRIVATE d3d11 d3dcompiler dxgi)
yavcu_common(yavcu_reshade)
set(AMF_ROOT "${CMAKE_SOURCE_DIR}/third_party/amf/amf" CACHE PATH "The 'amf' folder of the AMF SDK")
if(NOT EXISTS "${AMF_ROOT}/public/include/components/FRC.h")
  message(FATAL_ERROR "AMF headers not found under ${AMF_ROOT}. Run scripts/fetch-amf.ps1 first.")
endif()
add_library(yavcu_output STATIC
  output/presenter.h
  output/output_device.h
  output/d3d11_output_device.h output/d3d11_output_device.cpp
  output/d3d12_output_device.h output/d3d12_output_device.cpp
  output/d3d10_output_device.h output/d3d10_output_device.cpp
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
target_link_libraries(yavcu_output PUBLIC yavcu_core PRIVATE d3d11 d3d12 d3d10_1 dxgi d3dcompiler version)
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
# The program's icon (IDI_ICON1, drawn by tools/icon/make_icon.py), the same way.
configure_file(app/yavcu.rc.in "${CMAKE_CURRENT_BINARY_DIR}/yavcu.rc" @ONLY)
set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/yavcu.rc" PROPERTIES
  OBJECT_DEPENDS "${CMAKE_SOURCE_DIR}/src/app/yavcu.ico")

# OBS's properties panel (plan 15): obs-studio/shared/properties-view and the helper widgets of obs-studio/shared/qt it uses,
# compiled where they are (nothing is copied or changed; GPL-2.0-or-later, like the program). In OBS's tree they are INTERFACE
# libraries whose files join each user; here they form one static library, built with OBS's own options
# (obs-studio/cmake/windows/compilerconfig.cmake and cmake/common/compiler_common.cmake: C++17, /W3). The program's /W4 is for
# its own code.
set(OBS_SHARED "${OBS_ROOT}/shared")
add_library(obs_properties_view STATIC
  "${OBS_SHARED}/properties-view/properties-view.cpp"
  "${OBS_SHARED}/properties-view/properties-view.hpp"
  "${OBS_SHARED}/properties-view/properties-view.moc.hpp"
  "${OBS_SHARED}/properties-view/double-slider.cpp"
  "${OBS_SHARED}/properties-view/double-slider.hpp"
  "${OBS_SHARED}/properties-view/spinbox-ignorewheel.cpp"
  "${OBS_SHARED}/properties-view/spinbox-ignorewheel.hpp"
  "${OBS_SHARED}/qt/wrappers/qt-wrappers.cpp"
  "${OBS_SHARED}/qt/wrappers/qt-wrappers.hpp"
  "${OBS_SHARED}/qt/plain-text-edit/plain-text-edit.cpp"
  "${OBS_SHARED}/qt/plain-text-edit/plain-text-edit.hpp"
  "${OBS_SHARED}/qt/vertical-scroll-area/vertical-scroll-area.cpp"
  "${OBS_SHARED}/qt/vertical-scroll-area/vertical-scroll-area.hpp"
  "${OBS_SHARED}/qt/slider-ignorewheel/slider-ignorewheel.cpp"
  "${OBS_SHARED}/qt/slider-ignorewheel/slider-ignorewheel.hpp"
  "${OBS_SHARED}/qt/icon-label/IconLabel.cpp"
  "${OBS_SHARED}/qt/icon-label/IconLabel.hpp"
  "${OBS_SHARED}/qt/obs-spinbox/AutoSelectLineEdit.cpp"
  "${OBS_SHARED}/qt/obs-spinbox/AutoSelectLineEdit.hpp"
  "${OBS_SHARED}/qt/obs-spinbox/DoubleSpinBox.cpp"
  "${OBS_SHARED}/qt/obs-spinbox/DoubleSpinBox.hpp"
  "${OBS_SHARED}/qt/obs-spinbox/SpinBox.cpp"
  "${OBS_SHARED}/qt/obs-spinbox/SpinBox.hpp")
set(OBS_PANEL_INCLUDES
  "${OBS_SHARED}/properties-view"
  "${OBS_SHARED}/qt/wrappers"
  "${OBS_SHARED}/qt/plain-text-edit"
  "${OBS_SHARED}/qt/vertical-scroll-area"
  "${OBS_SHARED}/qt/slider-ignorewheel"
  "${OBS_SHARED}/qt/icon-label"
  "${OBS_SHARED}/qt/obs-spinbox")
# PRIVATE: only ui/filter_panel.cpp, ui/properties_keyboard.cpp, ui/record_dialog.cpp and ui/main_window_record.cpp (below) see OBS's and libobs's headers besides the library itself, so the build still
# enforces that OBS headers stay out of the program's other files.
target_include_directories(obs_properties_view PRIVATE ${OBS_PANEL_INCLUDES})
target_link_libraries(obs_properties_view PRIVATE OBS::libobs OBS::obs-frontend-api Qt6::Widgets)
target_compile_options(obs_properties_view PRIVATE /W3 /utf-8 /permissive- /Zc:__cplusplus /Zc:preprocessor)
target_compile_definitions(obs_properties_view PRIVATE NOMINMAX UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_WARNINGS)
# AUTOMOC handles the files' own includes of moc_<name>.cpp; properties-view.moc.hpp, which no file includes that way, is moc'd
# into the library's mocs_compilation.cpp because it is listed above.
set_target_properties(obs_properties_view PROPERTIES AUTOMOC ON CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)

add_executable(yavcu
  app/main.cpp
  app/capture_choice.h app/capture_choice.cpp
  app/viewer.h app/viewer.cpp
  app/first_run_check.h app/first_run_check.cpp
  app/foreground_watch.h app/foreground_watch.cpp
  app/background_windows.h app/background_windows.cpp
  app/check_harness.h app/check_harness.cpp
  app/plugin_start.h app/plugin_start.cpp app/plugin_check.h app/plugin_check.cpp
  app/filter_start.h app/filter_start.cpp app/filter_check.h app/filter_check.cpp
  app/selftest.h app/selftest.cpp
  app/selftest_common.h app/selftest_scaling.h app/selftest_scaling.cpp app/selftest_scaling_bench.cpp
  app/selftest_framegen.h app/selftest_framegen.cpp app/selftest_adaptive.h app/selftest_adaptive.cpp
  app/selftest_limit.h app/selftest_limit.cpp
  app/selftest_preview.h app/selftest_preview.cpp
  app/selftest_filters.h app/selftest_filters.cpp
  app/selftest_sync.h app/selftest_sync.cpp
  app/selftest_record.h app/selftest_record.cpp
  app/selftest_shader_cache.h app/selftest_shader_cache.cpp
  app/selftest_renderer.h app/selftest_renderer.cpp
  app/selftest_driver.h app/selftest_driver.cpp
  app/selftest_gpu.h app/selftest_gpu.cpp
  app/ui_check.h app/ui_check.cpp
  app/ui_check_sections.h app/ui_check_window.cpp app/ui_check_window_capture.cpp app/ui_check_game_capture.cpp app/ui_check_audio.cpp app/ui_check_dialog.cpp app/ui_check_live.cpp
  app/ui_check_theme.cpp app/ui_check_framegen.cpp app/ui_check_limit.cpp app/ui_check_video.cpp app/ui_check_status.cpp
  app/ui_check_scaling.cpp app/ui_check_adaptive.cpp app/ui_check_multipliers.cpp app/ui_check_screenshots.cpp app/ui_check_volume.cpp app/ui_check_picture_click.cpp app/ui_check_record.cpp app/ui_check_live_record.cpp
  app/ui_check_sync.cpp app/ui_check_preview.cpp app/ui_check_plugins.cpp app/ui_check_filters.cpp app/ui_check_renderer.cpp app/ui_check_driver.cpp app/ui_check_quality.cpp app/ui_check_gpu.cpp
  app/ui_check_reshade.cpp app/ui_check_profiles.cpp app/ui_check_deinterlace.cpp app/ui_check_filter_helpers.h
  ui/theme.h ui/theme.cpp
  ui/video_widget.h ui/video_widget.cpp
  ui/flow_layout.h ui/flow_layout.cpp
  ui/main_window.h ui/main_window.cpp ui/main_window_menus.cpp ui/main_window_status.cpp ui/main_window_video.cpp
  ui/main_window_screenshots.cpp ui/main_window_checks.cpp ui/main_window_notices.cpp ui/main_window_audio.cpp
  ui/main_window_profiles.cpp ui/main_window_deinterlace.cpp ui/main_window_click.cpp ui/main_window_record.cpp
  ui/volume_control.h ui/volume_control.cpp
  ui/video_menu.h ui/video_menu.cpp ui/window_shared.h ui/window_shared.cpp
  ui/preview_window.h ui/preview_window.cpp
  ui/capture_source_dialog.h ui/capture_source_dialog.cpp
  ui/sync_offset_dialog.h ui/sync_offset_dialog.cpp
  ui/profile_name_dialog.h ui/profile_name_dialog.cpp
  ui/crop_dialog.h ui/crop_dialog.cpp
  ui/sharpness_dialog.h ui/sharpness_dialog.cpp ui/scale_factor_dialog.h ui/scale_factor_dialog.cpp
  ui/target_frame_rate_dialog.h ui/target_frame_rate_dialog.cpp
  ui/frame_rate_limit_dialog.h ui/frame_rate_limit_dialog.cpp
  ui/plugins_dialog.h ui/plugins_dialog.cpp
  ui/filter_panel.h ui/filter_panel.cpp
  ui/properties_keyboard.h ui/properties_keyboard.cpp
  ui/record_dialog.h ui/record_dialog.cpp
  ui/filters_window.h ui/filters_window.cpp
  ui/settings_dialog.h ui/settings_dialog.cpp ui/key_capture_dialog.h ui/key_capture_dialog.cpp
  "${CMAKE_CURRENT_BINARY_DIR}/scaling_shaders.rc"
  "${CMAKE_CURRENT_BINARY_DIR}/yavcu.rc")
# Plan 24, plan 25: the ui check's ReShade and profile sections copy the program's own test shaders from the source tree.
set_source_files_properties(app/ui_check_reshade.cpp app/ui_check_profiles.cpp PROPERTIES
  COMPILE_DEFINITIONS "YAVCU_RESHADE_TESTS=\"${CMAKE_SOURCE_DIR}/tests/reshade\"")
# These include OBS's panel (properties-view.hpp) and libobs; no other file of yavcu gets their include paths.
set_source_files_properties(ui/filter_panel.cpp ui/properties_keyboard.cpp ui/record_dialog.cpp ui/main_window_record.cpp PROPERTIES
  INCLUDE_DIRECTORIES "${OBS_PANEL_INCLUDES};$<TARGET_PROPERTY:OBS::libobs,INTERFACE_INCLUDE_DIRECTORIES>")
target_link_libraries(yavcu PRIVATE yavcu_core yavcu_engine yavcu_output obs_properties_view Qt6::Widgets shell32 ole32 uuid dwmapi d3d11 d3dcompiler)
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
# ReShade's effect compiler (third_party/reshadefx, BSD-3-Clause) is compiled into yavcu.exe: its licence beside the program.
add_custom_command(TARGET yavcu POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/third_party/reshadefx/LICENSE.md"
          "${YAVCU_DIST}/bin/64bit/third-party-licences/reshadefx.txt"
  VERBATIM)
# OBS's properties panel (obs-studio/shared/properties-view and helpers) is compiled into yavcu.exe, GPL-2.0-or-later: the
# licence text beside the program.
add_custom_command(TARGET yavcu POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${OBS_ROOT}/COPYING"
          "${YAVCU_DIST}/bin/64bit/third-party-licences/obs-studio.txt"
  VERBATIM)
# The program's own licence and the notices, beside the program; the AMF SDK headers' licence; and the licences of the OBS
# dependency packs (Qt, FFmpeg, x264 and the rest) whose DLLs make-dist.ps1 copies into dist.
add_custom_command(TARGET yavcu POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/LICENSE" "${YAVCU_DIST}/bin/64bit/LICENSE.txt"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/THIRD_PARTY_NOTICES.md"
          "${YAVCU_DIST}/bin/64bit/THIRD_PARTY_NOTICES.txt"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${AMF_ROOT}/../LICENSE.txt"
          "${YAVCU_DIST}/bin/64bit/third-party-licences/amf.txt"
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${_obs_deps}/licenses" "${YAVCU_DIST}/bin/64bit/third-party-licences/obs-deps"
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${_obs_qt}/licenses" "${YAVCU_DIST}/bin/64bit/third-party-licences/obs-deps"
  VERBATIM)
