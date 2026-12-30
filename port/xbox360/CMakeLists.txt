# Xbox 360 build with the free xSDK kit; see build.sh.
cmake_minimum_required(VERSION 3.25)
project(redriver_xbox360 C CXX)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 14)

include(${CMAKE_CURRENT_SOURCE_DIR}/../sources.cmake)
set(PORT ${CMAKE_CURRENT_SOURCE_DIR}/..)

# The .xex and its log take the target's name: default.xex, default.log.
add_executable(default ${GAME_SOURCES} system_xenon.c files_xenon.c audio_xenon.c
  ${PORT}/audio/al_mix.c ${PORT}/audio/reverb.c ${PORT}/common/language.c ${PORT}/common/text.c ${PORT}/common/watch.c ${PORT}/common/wav.c
  ${PORT}/render/glide_vk.c ${PORT}/render/mips.c ${PORT}/render/gpu_vk.c ${SHADER_DIR}/glide_shaders.c)
target_include_directories(default PRIVATE ${GAME_INCLUDES} ${PORT}/common ${PORT}/audio ${PORT}/render ${PORT}/host/stubs
  ${SHADER_DIR} ${VULKAN}/include ${VULKAN}/third_party/vulkan-headers/include)
target_compile_definitions(default PRIVATE ${GAME_DEFINITIONS})
target_compile_options(default PRIVATE ${GAME_OPTIONS} -O2 -fstack-usage)
# Text files (files_xenon.c), the game's own log, and what the game waits for (system_xenon.c)
target_link_options(default PRIVATE -Wl,--wrap=fopen,--wrap=LogQuick,--wrap=WaitForSync
  -Wl,--wrap=ControlAI,--wrap=GlobalTimeStep,--wrap=DrawMap,--wrap=DrawCivilianCars,--wrap=DisplayPedestrians
  -Wl,--wrap=DrawRearViewMirror,--wrap=StartOfFrame,--wrap=EndOfFrame)
target_link_libraries(default PRIVATE ${VULKAN}/build/libvulkan4xenon.a)
set_target_properties(default PROPERTIES LINK_DEPENDS ${VULKAN}/build/libvulkan4xenon.a)
# Test build (xpilot360): the PC gives controller input, takes pictures and ends the game. Never in a release.
if(XPILOT_DIR)
  include(${XPILOT_DIR}/jeu/xpilot.cmake)
  xpilot_ajouter(default)
endif()
xsdk_add_xex(default TITLE_ID 0x52443101 NAME "REDRIVER")
