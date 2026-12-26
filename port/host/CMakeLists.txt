# Headless host build of Driver: the same sources for x86 (little-endian) and PowerPC (big-endian,
# run under qemu-ppc), with SDL, OpenAL and the OpenGL device replaced by stubs. After
# port/host of the Driver 2 port.
cmake_minimum_required(VERSION 3.25)
project(redriver_host C CXX)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 14)

include(${CMAKE_CURRENT_SOURCE_DIR}/../sources.cmake)
file(GLOB STUB_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/stubs/*.c
  ${CMAKE_CURRENT_SOURCE_DIR}/../common/*.c)

add_executable(redriver-host ${GAME_SOURCES} ${STUB_SOURCES})
target_include_directories(redriver-host PRIVATE ${GAME_INCLUDES} ${CMAKE_CURRENT_SOURCE_DIR}/stubs
  ${CMAKE_CURRENT_SOURCE_DIR}/../common)
target_compile_definitions(redriver-host PRIVATE ${GAME_DEFINITIONS})
target_compile_options(redriver-host PRIVATE ${GAME_OPTIONS} -g -O1 -fno-pie
  -funwind-tables -fasynchronous-unwind-tables)
# The game's file names are Windows ones: stubs/paths.c finds the files.
target_link_options(redriver-host PRIVATE -static -no-pie
  -Wl,--wrap=fopen,--wrap=fopen64,--wrap=remove,--wrap=rename,--wrap=mkdir,--wrap=signal)
target_link_libraries(redriver-host PRIVATE m pthread)
