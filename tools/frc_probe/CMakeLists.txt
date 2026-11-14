cmake_minimum_required(VERSION 3.28)
project(frc_probe LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(AMF_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/amf/amf" CACHE PATH "The 'amf' folder of the AMF SDK")
if(NOT EXISTS "${AMF_ROOT}/public/include/components/FRC.h")
  message(FATAL_ERROR "AMF headers not found under ${AMF_ROOT}. Run scripts/fetch-amf.ps1 first.")
endif()

add_executable(frc_probe main.cpp)
target_include_directories(frc_probe PRIVATE "${AMF_ROOT}")
target_compile_options(frc_probe PRIVATE /W4 /utf-8 /permissive-)
target_compile_definitions(frc_probe PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(frc_probe PRIVATE d3d11 dxgi)
