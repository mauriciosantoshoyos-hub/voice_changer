cmake_minimum_required(VERSION 3.16)
project(voice_changer VERSION 0.1.0 LANGUAGES CXX)

include(GNUInstallDirs)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

option(VC_WERROR "Treat warnings in this project's own code as errors" OFF)
set(VC_SANITIZE "" CACHE STRING "Sanitizers for every target, such as address,undefined or thread")
if(VC_SANITIZE)
  add_compile_options(-fsanitize=${VC_SANITIZE} -g -fno-omit-frame-pointer)
  add_link_options(-fsanitize=${VC_SANITIZE})
endif()

# Warnings apply to this project's code only, not to vendored libraries.
add_library(vc_warnings INTERFACE)
target_compile_options(vc_warnings INTERFACE -Wall -Wextra -Wpedantic -Wshadow -Wconversion $<$<BOOL:${VC_WERROR}>:-Werror>)

find_package(Threads REQUIRED)

add_library(vc_core STATIC
  src/analysis/meter_cache.cpp
  src/analysis/waveform.cpp
  src/analysis/voice_meter.cpp
  src/core/files.cpp
  src/core/pacing.cpp
  src/dsp/biquad.cpp
  src/dsp/chain.cpp
  src/dsp/effects.cpp
  src/dsp/input.cpp
  src/dsp/fft.cpp
  src/dsp/pitch.cpp
  src/dsp/shifter.cpp
  src/dsp/spectral.cpp
  src/dsp/voice.cpp
  src/engine/engine.cpp
  src/engine/player.cpp
  src/presets/preset.cpp
  src/tape/recorder.cpp
  src/tape/render.cpp
  src/tape/export.cpp
  src/tape/render_job.cpp
  src/tape/takes.cpp
  src/tape/wav.cpp
  src/core/prefs.cpp
)
target_include_directories(vc_core PUBLIC ${CMAKE_SOURCE_DIR}/src)
target_include_directories(vc_core SYSTEM PUBLIC ${CMAKE_SOURCE_DIR}/third_party)
target_link_libraries(vc_core PUBLIC Threads::Threads PRIVATE vc_warnings)

# The panel draws with Dear ImGui alone, so the tests can draw it without a window.
add_library(vc_panel STATIC
  src/gui/app.cpp
  src/gui/font_data.cpp
  src/gui/guide.cpp
  src/gui/theme.cpp
  src/gui/widgets.cpp
  third_party/imgui/imgui.cpp
  third_party/imgui/imgui_draw.cpp
  third_party/imgui/imgui_tables.cpp
  third_party/imgui/imgui_widgets.cpp
)
target_include_directories(vc_panel SYSTEM PUBLIC ${CMAKE_SOURCE_DIR}/third_party/imgui)
target_link_libraries(vc_panel PUBLIC vc_core)

add_executable(voice-changer-render src/standalone/render_main.cpp)
target_link_libraries(voice-changer-render PRIVATE vc_core vc_warnings)
install(TARGETS voice-changer-render RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

add_executable(voice-changer-compare src/standalone/compare_main.cpp)
target_link_libraries(voice-changer-compare PRIVATE vc_core vc_warnings)
install(TARGETS voice-changer-compare RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

enable_testing()
add_executable(vc_tests
  tests/test_main.cpp
  tests/test_dsp.cpp
  tests/test_effects.cpp
  tests/test_input.cpp
  tests/test_pacing.cpp
  tests/test_waveform.cpp
  tests/test_export.cpp
  tests/test_engine.cpp
  tests/test_files.cpp
  tests/test_meter.cpp
  tests/test_panel.cpp
  tests/test_presets.cpp
  tests/test_prefs.cpp
  tests/test_render.cpp
  tests/test_tape.cpp
  tests/test_takes.cpp
)
target_include_directories(vc_tests SYSTEM PRIVATE ${CMAKE_SOURCE_DIR}/third_party/doctest)
target_compile_definitions(vc_tests PRIVATE VC_SOURCE_PRESET_DIR="${CMAKE_SOURCE_DIR}/presets")
target_link_libraries(vc_tests PRIVATE vc_core vc_panel vc_warnings)
add_test(NAME vc_tests COMMAND vc_tests)

find_package(SDL2 QUIET)
set(OpenGL_GL_PREFERENCE GLVND)
find_package(OpenGL QUIET)
find_package(X11 QUIET)
if(SDL2_FOUND AND OpenGL_FOUND)
  # Vendored backends get no warnings of this project's.
  add_library(vc_backends STATIC
    third_party/imgui/backends/imgui_impl_opengl3.cpp
    third_party/imgui/backends/imgui_impl_sdl2.cpp
  )
  target_include_directories(vc_backends SYSTEM PUBLIC ${CMAKE_SOURCE_DIR}/third_party/imgui/backends)
  target_link_libraries(vc_backends PUBLIC vc_panel SDL2::SDL2 OpenGL::GL)

  add_executable(voice-changer
    src/standalone/audio_io.cpp
    src/standalone/display_scale.cpp
    src/standalone/main.cpp
  )
  target_link_libraries(voice-changer PRIVATE vc_backends vc_warnings)
  if(X11_FOUND)
    target_compile_definitions(voice-changer PRIVATE VC_WITH_X11)
    target_link_libraries(voice-changer PRIVATE X11::X11)
  endif()
  install(TARGETS voice-changer RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
  install(FILES data/voice-changer.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
else()
  message(WARNING "SDL2 or OpenGL not found: building without the voice-changer program itself")
endif()
install(DIRECTORY presets/ DESTINATION ${CMAKE_INSTALL_DATADIR}/voice_changer/presets FILES_MATCHING PATTERN "*.json")
