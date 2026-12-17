cmake_minimum_required(VERSION 3.20)
project(Teletouche LANGUAGES CXX)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "Teletouche builds for x64 only.")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# Static CRT so the exe runs standalone.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_compile_definitions(UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00)

# Helper to apply strict options only to our own targets (not ImGui).
function(fk_strict target)
  target_compile_options(${target} PRIVATE /W4 /WX /permissive- /utf-8 /EHsc)
endfunction()

# ---- Dear ImGui (no /WX — third-party) --------------------------------------
add_library(imgui STATIC
  third_party/imgui/imgui.cpp
  third_party/imgui/imgui_draw.cpp
  third_party/imgui/imgui_tables.cpp
  third_party/imgui/imgui_widgets.cpp
  third_party/imgui/backends/imgui_impl_win32.cpp
  third_party/imgui/backends/imgui_impl_dx11.cpp
)
target_include_directories(imgui PUBLIC third_party/imgui third_party/imgui/backends)
target_compile_options(imgui PRIVATE /W0 /EHsc /utf-8)
target_link_libraries(imgui PUBLIC d3d11 dxgi)

# ---- Core library -----------------------------------------------------------
add_library(fk_core STATIC
  src/biometric.cpp
  src/dispatch.cpp
  src/util.cpp
  src/logger.cpp
  src/config.cpp
  src/actions.cpp
  src/autostart.cpp
  src/tray.cpp
  src/app.cpp
)
target_include_directories(fk_core PUBLIC src third_party)
target_link_libraries(fk_core PUBLIC winbio advapi32 shell32 ole32 comdlg32 uuid)
fk_strict(fk_core)

# ---- Phase 0: read-only baseline tool ---------------------------------------
add_executable(fk_baseline tools/baseline.cpp)
target_link_libraries(fk_baseline PRIVATE fk_core)
fk_strict(fk_baseline)

# ---- Phase 1: learn mode ----------------------------------------------------
add_executable(fk_learn tools/learn.cpp)
target_link_libraries(fk_learn PRIVATE fk_core user32 wtsapi32 gdi32)
fk_strict(fk_learn)

# ---- Phase 2: enrollment feasibility ----------------------------------------
add_executable(fk_enroll tools/enroll.cpp)
target_link_libraries(fk_enroll PRIVATE fk_core user32 gdi32)
fk_strict(fk_enroll)

# ---- Unit tests (no sensor, no framework) -----------------------------------
add_executable(fk_tests tests/tests.cpp)
target_include_directories(fk_tests PRIVATE src third_party)
target_link_libraries(fk_tests PRIVATE fk_core)
fk_strict(fk_tests)

# ---- Main app (WIN32 subsystem) ---------------------------------------------
add_executable(Teletouche WIN32 src/main.cpp src/ui.cpp)
target_link_libraries(Teletouche PRIVATE fk_core imgui user32 wtsapi32 gdi32 dwmapi)
fk_strict(Teletouche)
