cmake_minimum_required(VERSION 3.24)
project(SmissCapture LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(core INTERFACE)
target_include_directories(core INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/src)

add_executable(smiss_capture
  src/main.cpp
  src/MfEnumerate.cpp
  src/MfVideoSource.cpp
  src/Renderer.cpp
  src/Viewer.cpp
)
target_link_libraries(smiss_capture PRIVATE core)

if(WIN32)
  target_link_libraries(smiss_capture PRIVATE mfplat mf mfreadwrite mfuuid d3d11 dxgi d3dcompiler ole32 user32)
  target_compile_definitions(smiss_capture PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
endif()
