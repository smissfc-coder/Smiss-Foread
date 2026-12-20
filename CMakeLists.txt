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
  src/RendererOverlay.cpp
  src/Viewer.cpp
  src/Settings.cpp
  src/SettingsSave.cpp
  src/MpvPlayer.cpp
  src/AudioPassthrough.cpp
  src/Recorder.cpp
  src/Screenshot.cpp
)
target_link_libraries(smiss_capture PRIVATE core)

if(WIN32)
  target_link_libraries(smiss_capture PRIVATE mfplat mf mfreadwrite mfuuid d3d11 dxgi d3dcompiler ole32 user32 shell32 comdlg32 avrt windowscodecs)
  target_compile_definitions(smiss_capture PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
endif()

# Dear ImGui is downloaded at configure time (needs git and internet once).
include(FetchContent)
FetchContent_Declare(imgui
  GIT_REPOSITORY https://github.com/ocornut/imgui.git
  GIT_TAG v1.91.9
  GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(imgui)
target_sources(smiss_capture PRIVATE
  ${imgui_SOURCE_DIR}/imgui.cpp
  ${imgui_SOURCE_DIR}/imgui_draw.cpp
  ${imgui_SOURCE_DIR}/imgui_tables.cpp
  ${imgui_SOURCE_DIR}/imgui_widgets.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_win32.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_dx11.cpp)
target_include_directories(smiss_capture PRIVATE ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)

# Optional libmpv player. Put the mpv headers in third_party/mpv/include/mpv
# and libmpv-2.dll in third_party/mpv. The DLL is loaded at runtime.
set(MPV_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/third_party/mpv)
if(EXISTS ${MPV_ROOT}/include/mpv/render_d3d11.h)
  message(STATUS "libmpv headers found: player enabled")
  target_include_directories(smiss_capture PRIVATE ${MPV_ROOT}/include)
  target_compile_definitions(smiss_capture PRIVATE SMISS_HAVE_MPV)
  if(EXISTS ${MPV_ROOT}/libmpv-2.dll)
    add_custom_command(TARGET smiss_capture POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different ${MPV_ROOT}/libmpv-2.dll $<TARGET_FILE_DIR:smiss_capture>)
  endif()
else()
  message(WARNING "libmpv headers not found in third_party/mpv/include/mpv: building without the player")
endif()
