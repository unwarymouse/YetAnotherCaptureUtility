cmake_minimum_required(VERSION 3.28)
project(yavcu VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(OBS_ROOT "${CMAKE_SOURCE_DIR}/obs-studio")
set(OBS_DEV "${OBS_ROOT}/build_x64/install-dev")
set(YAVCU_DIST "${CMAKE_SOURCE_DIR}/dist")
file(GLOB _obs_deps "${OBS_ROOT}/.deps/obs-deps-20*-x64")
file(GLOB _obs_qt "${OBS_ROOT}/.deps/obs-deps-qt6-*-x64")
if(NOT EXISTS "${OBS_DEV}/cmake/libobsConfig.cmake" OR NOT _obs_deps OR NOT _obs_qt)
  message(FATAL_ERROR "The OBS build is missing. Run scripts/build-obs.ps1 first.")
endif()
if(NOT EXISTS "${YAVCU_DIST}/bin/64bit/obs.dll")
  message(FATAL_ERROR "dist/ is missing. Run scripts/make-dist.ps1 first.")
endif()
list(PREPEND CMAKE_PREFIX_PATH "${OBS_DEV}" ${_obs_deps} ${_obs_qt})

find_package(libobs REQUIRED CONFIG)
# The OBS frontend API: OBS's properties panel (plan 15) asks it whether OBS's theme is dark. The shipped obs-frontend-api.dll has
# no frontend behind it and answers false.
find_package(obs-frontend-api REQUIRED CONFIG)
find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets)

function(yavcu_common target)
  target_compile_options(${target} PRIVATE /W4 /utf-8 /permissive-)
  target_compile_definitions(${target} PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
endfunction()

enable_testing()
add_subdirectory(src)
add_subdirectory(src/game_capture)
add_subdirectory(tests)
add_subdirectory(tools/d3d12_probe)
add_subdirectory(tools/fullscreen_probe)
