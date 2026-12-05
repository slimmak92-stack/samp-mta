cmake_minimum_required(VERSION 3.20)
project(SampCustom LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>") # static CRT, no vcredist needed

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "Build as x86: gta_sa.exe is 32-bit. Use: cmake -A Win32")
endif()

add_compile_definitions(UNICODE _UNICODE NOMINMAX)

# Pure logic (no windows.h): address parsing, server file, SA-MP query packet parsing
add_library(pure_core STATIC launcher/query_parse.cpp launcher/store.cpp)
target_include_directories(pure_core PUBLIC launcher)

add_library(launch_core STATIC launcher/launch.cpp launcher/query_net.cpp)
target_include_directories(launch_core PUBLIC launcher)
target_link_libraries(launch_core PUBLIC pure_core ws2_32)

add_executable(launcher WIN32 launcher/main.cpp)
target_link_libraries(launcher PRIVATE launch_core gdiplus comctl32 shell32 ole32 user32 gdi32)
set_target_properties(launcher PROPERTIES OUTPUT_NAME "launcher")

add_library(samp_ext SHARED ext/samp_ext.cpp)
