cmake_minimum_required(VERSION 3.20)
project(RE4EmotesProbe LANGUAGES CXX)

if(NOT WIN32)
  message(FATAL_ERROR "Este projeto deve ser compilado no Windows com MSVC x86.")
endif()
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "RE4 UHD bio4.exe e 32-bit. Compile com -A Win32.")
endif()

set(IMGUI_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui)
set(IMGUI_SOURCES
    ${IMGUI_DIR}/imgui.cpp
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp
    ${IMGUI_DIR}/backends/imgui_impl_dx9.cpp)

add_library(re4_emotes_proxy SHARED
    src/xinput_proxy_probe.cpp
    src/xinput1_3.def
    ${IMGUI_SOURCES})
set_target_properties(re4_emotes_proxy PROPERTIES OUTPUT_NAME "xinput1_3" PREFIX "")
target_compile_features(re4_emotes_proxy PRIVATE cxx_std_17)
target_include_directories(re4_emotes_proxy PRIVATE src ${IMGUI_DIR})
target_link_libraries(re4_emotes_proxy PRIVATE shell32 user32 d3d9 ole32 windowscodecs winmm xaudio2)
target_compile_definitions(re4_emotes_proxy PRIVATE
    WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS
    IMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS IMGUI_DISABLE_WIN32_DEFAULT_IME_FUNCTIONS)
if(MSVC)
    target_compile_options(re4_emotes_proxy PRIVATE /W4 /EHsc /utf-8)
    # o codigo do ImGui nao e nosso: silencia avisos dele
    set_source_files_properties(${IMGUI_SOURCES} PROPERTIES COMPILE_OPTIONS "/W0")
    target_link_options(re4_emotes_proxy PRIVATE /MACHINE:X86)
endif()
