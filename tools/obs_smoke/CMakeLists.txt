cmake_minimum_required(VERSION 3.28)
project(obs_smoke LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(YAVCU_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../..")

# The post-build step copies obs_smoke.exe into the runtime tree, which must already exist.
if(NOT IS_DIRECTORY "${YAVCU_ROOT}/dist/bin/64bit")
  message(FATAL_ERROR "The runtime tree ${YAVCU_ROOT}/dist/bin/64bit does not exist. "
                      "Run scripts\\make-dist.ps1 first, then configure obs_smoke again.")
endif()

set(OBS_ROOT "${YAVCU_ROOT}/obs-studio")
file(GLOB _obs_deps "${OBS_ROOT}/.deps/obs-deps-20*-x64")
list(PREPEND CMAKE_PREFIX_PATH "${OBS_ROOT}/build_x64/install-dev" ${_obs_deps})

find_package(libobs REQUIRED CONFIG)

add_executable(obs_smoke main.cpp)
target_link_libraries(obs_smoke PRIVATE OBS::libobs)
target_compile_options(obs_smoke PRIVATE /W4 /utf-8 /permissive-)
target_compile_definitions(obs_smoke PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
add_custom_command(TARGET obs_smoke POST_BUILD
  COMMAND "${CMAKE_COMMAND}" -E copy "$<TARGET_FILE:obs_smoke>" "${YAVCU_ROOT}/dist/bin/64bit/")
