cmake_minimum_required(VERSION 3.20)
cmake_policy(SET CMP0091 NEW)
project(Osteon CXX RC)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>") # static CRT: Osteon.exe runs without the VC++ redistributable
if(MSVC)
  add_compile_options(/W3 /utf-8 /permissive- /EHsc /Zi) # /Zi: keep symbols (Osteon.pdb) so crash reports can be read
  add_compile_definitions(_CRT_SECURE_NO_WARNINGS NOMINMAX UNICODE _UNICODE)
endif()

# OSTEON_ASAN: build everything with AddressSanitizer (build.bat asan). Out-of-bounds reads and writes, use after free
# and double frees stop the program with a report instead of corrupting memory silently.
option(OSTEON_ASAN "Build with AddressSanitizer" OFF)
if(OSTEON_ASAN AND MSVC)
  add_compile_options(/fsanitize=address)
  add_compile_definitions(OSTEON_ASAN=1)
  add_link_options(/INCREMENTAL:NO /DEBUG)
endif()

# OSTEON_STRICT: the code-quality build (build.bat check). Warnings are errors and the Microsoft code analyzer
# (/analyze) checks Osteon's own code for null dereferences, buffer overruns and uninitialized values. Third-party
# headers (ImGui, nlohmann/json) are left out of both.
option(OSTEON_STRICT "Warnings as errors and code analysis" OFF)
function(osteon_strict target)
  if(OSTEON_STRICT AND MSVC)
    # C6246 (a name reused in a nested block) is left off: it is style, and renaming working code is riskier.
    target_compile_options(${target} PRIVATE /WX /analyze /analyze:external- /external:anglebrackets /external:W0 /wd6246)
  endif()
endfunction()

file(GLOB ENGINE_SRC CONFIGURE_DEPENDS src/engine/*.cpp)
add_library(osteon_engine STATIC ${ENGINE_SRC})
target_include_directories(osteon_engine PUBLIC src/engine)
target_include_directories(osteon_engine SYSTEM PUBLIC third_party/nlohmann)
osteon_strict(osteon_engine)

file(GLOB TEST_SRC CONFIGURE_DEPENDS tests/*.cpp)
add_executable(osteon_tests ${TEST_SRC})
target_link_libraries(osteon_tests PRIVATE osteon_engine)
target_include_directories(osteon_tests PRIVATE tests)
osteon_strict(osteon_tests)

# Reference-pose dumper used to check the Unity and Godot runtimes against the C++ engine.
add_executable(osteon_golden tools/golden_dump.cpp)
target_link_libraries(osteon_golden PRIVATE osteon_engine)

# Long-running fuzzer for the file readers (see tools/fuzz.cpp).
add_executable(osteon_fuzz tools/fuzz.cpp)
target_link_libraries(osteon_fuzz PRIVATE osteon_engine)
target_include_directories(osteon_fuzz PRIVATE tests)

set(IMGUI third_party/imgui)
add_library(imgui STATIC ${IMGUI}/imgui.cpp ${IMGUI}/imgui_draw.cpp ${IMGUI}/imgui_tables.cpp
  ${IMGUI}/imgui_widgets.cpp ${IMGUI}/backends/imgui_impl_win32.cpp ${IMGUI}/backends/imgui_impl_dx11.cpp)
target_include_directories(imgui SYSTEM PUBLIC ${IMGUI} ${IMGUI}/backends)

file(GLOB EDITOR_SRC CONFIGURE_DEPENDS src/editor/*.cpp)
if(EDITOR_SRC)
  add_executable(Osteon WIN32 ${EDITOR_SRC} src/editor/app.rc)
  set_source_files_properties(src/editor/app.rc PROPERTIES OBJECT_DEPENDS
    "${CMAKE_SOURCE_DIR}/assets/splash/splash.pak;${CMAKE_SOURCE_DIR}/runtimes/web/osteon.js;${CMAKE_SOURCE_DIR}/runtimes/web/osteon-webgl.js")
  # File > Export to Game Engine embeds the Unity package and the Godot addon (src/editor/runtime_files.rc).
  file(GLOB_RECURSE OSTEON_GAME_RUNTIME CONFIGURE_DEPENDS runtimes/unity/com.osteon2d.runtime/* runtimes/godot/addons/osteon2d/*)
  set_property(SOURCE src/editor/app.rc APPEND PROPERTY OBJECT_DEPENDS ${OSTEON_GAME_RUNTIME} "${CMAKE_SOURCE_DIR}/src/editor/runtime_files.rc")
  target_link_libraries(Osteon PRIVATE osteon_engine imgui d3d11 d3dcompiler dxgi windowscodecs ole32 shell32 comdlg32 dwmapi dbghelp winmm winhttp mfplat mfreadwrite mfuuid propsys)
  target_include_directories(Osteon PRIVATE src/editor)
  osteon_strict(Osteon)
  if(MSVC)
    target_link_options(Osteon PRIVATE /MANIFEST:NO /DEBUG /OPT:REF /OPT:ICF)
  endif()
  set_target_properties(Osteon PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})

  # Editor-layer tests (document model, undo, keying) without the UI.
  file(GLOB EDITOR_TEST_SRC CONFIGURE_DEPENDS tests/editor/*.cpp)
  add_executable(osteon_editor_tests ${EDITOR_TEST_SRC} tests/main.cpp src/editor/RootMotionDoc.cpp src/editor/RagdollDoc.cpp src/editor/StateMachineDoc.cpp src/editor/HitboxOps.cpp src/editor/Document.cpp src/editor/DocumentObjects.cpp src/editor/Util.cpp src/editor/Gfx.cpp src/editor/VideoWriter.cpp src/editor/SplashData.cpp src/editor/Layouts.cpp src/editor/Update.cpp src/editor/CrashReport.cpp src/editor/History.cpp src/editor/OpenList.cpp src/editor/WebExport.cpp src/editor/ExportJob.cpp src/editor/ShareLink.cpp src/editor/AnimExport.cpp src/editor/LottieExport.cpp src/editor/MediaReader.cpp src/editor/Mp4Writer.cpp src/editor/GameExport.cpp)
  target_link_libraries(osteon_editor_tests PRIVATE osteon_engine d3d11 d3dcompiler windowscodecs ole32 shell32 comdlg32 winhttp winmm mfplat mfreadwrite mfuuid propsys)
  target_include_directories(osteon_editor_tests PRIVATE src/editor tests)
  target_include_directories(osteon_editor_tests SYSTEM PRIVATE third_party/imgui)
  osteon_strict(osteon_editor_tests)
endif()
