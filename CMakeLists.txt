cmake_minimum_required(VERSION 3.25)
project(ShowMe VERSION 0.1.0 LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# Statische Laufzeit: die EXE braucht keine Redistributables.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_compile_definitions(UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX WINVER=0x0A00 _WIN32_WINNT=0x0A00 NTDDI_VERSION=0x0A000010)
add_compile_options(/W4 /WX /utf-8 /permissive- /EHs-c- /GR- /Zc:preprocessor)
add_compile_definitions(_HAS_EXCEPTIONS=0)
string(REPLACE "/EHsc" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
add_compile_options($<$<CONFIG:Release>:/O1> $<$<CONFIG:Release>:/GL> $<$<CONFIG:Release>:/Gw>)
add_link_options($<$<CONFIG:Release>:/LTCG> $<$<CONFIG:Release>:/OPT:REF,ICF> /INCREMENTAL:NO
                 $<$<CONFIG:Release>:/Brepro> /CETCOMPAT)
add_compile_options($<$<CONFIG:Release>:/Brepro>)

add_library(showme_core STATIC
  src/core/history.cpp
  src/core/format.cpp
  src/sensors/perflib.cpp
  src/sensors/cpu.cpp
  src/sensors/memory.cpp
  src/sensors/gpu.cpp
  src/sensors/nvidia.cpp
  src/sensors/disk.cpp
  src/sensors/network.cpp
  src/sensors/processes.cpp
  src/sensors/sampler.cpp
  src/analysis/diagnosis.cpp)
target_include_directories(showme_core PUBLIC src)
target_link_libraries(showme_core PUBLIC ntdll gdi32 advapi32 iphlpapi cfgmgr32 ws2_32 mincore)

add_executable(showme_probe tools/probe.cpp)
target_link_libraries(showme_probe PRIVATE showme_core)

enable_testing()
add_executable(showme_tests tests/tests.cpp)
target_link_libraries(showme_tests PRIVATE showme_core)
add_test(NAME showme_tests COMMAND showme_tests)
