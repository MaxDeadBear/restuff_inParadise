# restuff_inparadise - ReXGlue Recompiled Project
#
# SDK boilerplate lives in generated/rexglue.cmake.

cmake_minimum_required(VERSION 3.25)
project(restuff_inparadise LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(generated/rexglue.cmake)

# Sources
set(RESTUFFINPARADISE_SOURCES
    src/main.cpp
    src/hooks.cpp
    src/lua_mods.cpp
    src/achievements_menu.cpp
    src/audio/xaudio2_audio_system.cpp
    src/audio/xaudio2_audio_driver.cpp
)

if(WIN32)
    add_executable(restuff_inparadise WIN32 ${RESTUFFINPARADISE_SOURCES})
else()
    add_executable(restuff_inparadise ${RESTUFFINPARADISE_SOURCES})
endif()

# GPU_PLUGINS xenos stages the runtime-loaded Xenos GPU emulation plugin
# (rex::gpu-xenos) next to the executable. The new SDK extracted Xenos GPU
# emulation into this plugin, which ReXApp loads at startup when the
# `gpu_plugin` cvar is "xenos" (see RestuffInparadiseApp::OnPreSetup and the
# staged restuff_inparadise.toml). This project renders through the SDK's
# emulated GPU rather than its own renderer, so the plugin is required.
rexglue_setup_target(restuff_inparadise GPU_PLUGINS xenos)

# XAudio2 audio backend (Windows): xaudio2.lib for XAudio2Create, ole32 for COM.
if(WIN32)
    target_link_libraries(restuff_inparadise PRIVATE xaudio2 ole32)
endif()

# Stage a default runtime config (windowed mode + gpu_plugin=xenos) next to the
# executable. Copied only when absent so user edits survive rebuilds; delete the
# staged copy to regenerate it from this template.
add_custom_command(TARGET restuff_inparadise POST_BUILD
    COMMAND ${CMAKE_COMMAND}
        -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/restuff_inparadise.toml
        -DDST=$<TARGET_FILE_DIR:restuff_inparadise>/restuff_inparadise.toml
        -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/stage_default_config.cmake
    COMMENT "Staging default restuff_inparadise.toml (if absent)"
    VERBATIM
)
