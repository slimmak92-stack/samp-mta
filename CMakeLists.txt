cmake_minimum_required(VERSION 3.20)
project(SampCustom LANGUAGES CXX)
if(WIN32)
  enable_language(RC)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>") # static CRT, no vcredist needed

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "Build as x86: gta_sa.exe is 32-bit. Use: cmake -A Win32")
endif()

# Windows 10 and 11 only (per-monitor DPI v2, GetDpiForWindow, DWM rounded corners).
add_compile_definitions(UNICODE _UNICODE NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00)
if(MSVC)
  add_compile_options(/W4 /permissive- /utf-8)
endif()

# Pure logic (no windows.h): address parsing, server file, SA-MP query packets, plugin detection and policy
add_library(pure_core STATIC launcher/query_parse.cpp launcher/store.cpp launcher/plugins.cpp)
target_include_directories(pure_core PUBLIC launcher)

add_library(launch_core STATIC launcher/launch.cpp launcher/query_net.cpp)
target_include_directories(launch_core PUBLIC launcher)
target_link_libraries(launch_core PUBLIC pure_core ws2_32)

add_executable(launcher WIN32
  launcher/main.cpp launcher/app.cpp launcher/pages.cpp launcher/window.cpp
  launcher/launcher.rc launcher/launcher.manifest)
target_link_libraries(launcher PRIVATE launch_core gdiplus comctl32 shell32 ole32 user32 gdi32 dwmapi shlwapi)
set_target_properties(launcher PROPERTIES OUTPUT_NAME "launcher")

add_library(samp_ext SHARED ext/samp_ext.cpp)

# Checks that run without the game: cmake --build build --config Release && ctest --test-dir build -C Release
enable_testing()
add_executable(parse_tests tests/parse_tests.cpp)
target_link_libraries(parse_tests PRIVATE pure_core)
add_executable(plugin_tests tests/plugin_tests.cpp)
target_link_libraries(plugin_tests PRIVATE pure_core)
add_test(NAME parse_tests COMMAND parse_tests)
add_test(NAME plugin_tests COMMAND plugin_tests)
