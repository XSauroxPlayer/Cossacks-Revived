cmake_minimum_required(VERSION 3.24)
project(cossacks_revived C)
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "The game is 32-bit: configure with -A Win32")
endif()
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Our own DirectDraw (2D) and the game hooks: the ddraw.dll that goes next to dmcr.exe.
add_library(ddraw SHARED src/dd_main.c src/ddraw.c src/surface.c src/present.c src/game.c src/cdaudio.c src/video.c src/log.c src/ddraw.def)
set_target_properties(ddraw PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/ddraw ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/ddraw)
target_compile_definitions(ddraw PRIVATE WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
target_compile_options(ddraw PRIVATE /W3 /utf-8)
target_link_libraries(ddraw PRIVATE dxguid psapi d3d11 dxgi winmm ole32 vfw32)

# DirectPlay stub: no Windows prompt to install the DirectPlay feature unless [network] directplay=1.
add_library(dplayx SHARED dplayx/dplayx.c dplayx/dplayx.def)
set_target_properties(dplayx PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/dplayx ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/dplayx)
target_compile_definitions(dplayx PRIVATE _CRT_SECURE_NO_WARNINGS)

# Test tool: runs a program on a hidden desktop of its own (tools/run_test.ps1).
add_executable(deskrun ../tools/deskrun.c)
target_compile_definitions(deskrun PRIVATE _CRT_SECURE_NO_WARNINGS)
target_link_libraries(deskrun PRIVATE user32 gdi32)

# Cossacks.exe: the language window, then dmcr.exe
add_executable(launcher WIN32 ../launcher/launcher.c ../launcher/launcher.manifest)
set_target_properties(launcher PROPERTIES OUTPUT_NAME Cossacks RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/launcher)
target_compile_definitions(launcher PRIVATE UNICODE _UNICODE _WIN32_WINNT=0x0A00 WINVER=0x0A00)
target_compile_options(launcher PRIVATE /W3 /utf-8)
target_link_libraries(launcher PRIVATE comctl32 shell32)
