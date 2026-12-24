cmake_minimum_required(VERSION 3.25)
project(ShowMe VERSION 0.2.0 LANGUAGES CXX RC)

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
# Ordnerpfade gehen sonst in die Reihenfolge der Konstanten ein; so liefert jeder Ordner dieselbe EXE.
file(TO_NATIVE_PATH "${CMAKE_SOURCE_DIR}" SOURCE_ROOT)
add_compile_options(/experimental:deterministic "/pathmap:${SOURCE_ROOT}=.")

add_library(showme_core STATIC
  src/core/history.cpp
  src/core/format.cpp
  src/core/settings.cpp
  src/sensors/perflib.cpp
  src/sensors/cpu.cpp
  src/sensors/cpu_temp.cpp
  src/sensors/cpu_temp_service.cpp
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

add_library(showme_ui STATIC
  src/ui/canvas.cpp
  src/ui/icons.cpp
  src/ui/theme.cpp
  src/ui/model.cpp
  src/ui/view.cpp
  src/ui/quick.cpp
  src/ui/detail.cpp
  src/ui/settings_page.cpp
  src/ui/tray_icon.cpp)
target_compile_definitions(showme_ui PUBLIC SHOWME_VERSION=L"${PROJECT_VERSION}")
target_link_libraries(showme_ui PUBLIC showme_core d2d1 dwrite user32)

add_executable(ShowMe WIN32 src/app/main.cpp src/app/flyout.cpp src/app/access.cpp src/app/app.rc src/app/app.manifest)
target_link_libraries(ShowMe PRIVATE showme_ui dwmapi shell32 ole32 oleaut32 uiautomationcore delayimp)
# Zeichnen, Schrift und Bedienungshilfen lädt erst das geöffnete Fenster und gibt sie danach wieder frei.
target_link_options(ShowMe PRIVATE /DELAY:UNLOAD /DELAYLOAD:d2d1.dll /DELAYLOAD:dwrite.dll /DELAYLOAD:uiautomationcore.dll /DELAYLOAD:dwmapi.dll /DELAYLOAD:oleaut32.dll
                    # Bibliotheken nur aus System32, nie aus dem Ordner der EXE: Beim Einrichten der CPU-Temperatur läuft sie mit Adminrechten.
                    /DEPENDENTLOADFLAG:0x800)

add_executable(showme_preview tools/preview.cpp src/ui/assets.rc)
target_link_libraries(showme_preview PRIVATE showme_ui)

add_executable(showme_probe tools/probe.cpp)
target_link_libraries(showme_probe PRIVATE showme_core)

enable_testing()
add_executable(showme_tests tests/tests.cpp)
target_link_libraries(showme_tests PRIVATE showme_ui)
add_test(NAME showme_tests COMMAND showme_tests)
