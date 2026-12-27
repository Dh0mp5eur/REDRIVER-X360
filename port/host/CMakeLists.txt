# Headless host build of Driver: the same sources for x86 (little-endian) and PowerPC (big-endian,
# run under qemu-ppc), with SDL, OpenAL and the OpenGL device replaced by stubs. After
# port/host of the Driver 2 port.
cmake_minimum_required(VERSION 3.25)
project(redriver_host C CXX)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 14)

include(${CMAKE_CURRENT_SOURCE_DIR}/../sources.cmake)
file(GLOB STUB_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/stubs/*.c
  ${CMAKE_CURRENT_SOURCE_DIR}/../common/*.c ${CMAKE_CURRENT_SOURCE_DIR}/../audio/*.c)

# HOST_RENDER: nothing is drawn (traces), vk the console's renderer on a software Vulkan, gl the original
# OpenGL device on a software OpenGL (port/render/shot.sh). A big-endian build draws through a pipe.
set(HOST_RENDER "" CACHE STRING "")
if(HOST_RENDER)
  list(FILTER STUB_SOURCES EXCLUDE REGEX "video\\.c$")
  list(APPEND STUB_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/vk/screen.c)
  set(RENDER ${CMAKE_CURRENT_SOURCE_DIR}/../render)
  set(VULKAN_INCLUDES ${RENDER} ${SHADER_DIR} ${DEPS}/vulkan4xenon/include ${DEPS}/vulkan4xenon/third_party/vulkan-headers/include)
endif()
# Debian's unpacked 32-bit libraries (port/render/libs.sh), with their own loader
macro(link_with_libs target dir)
  target_link_options(${target} PRIVATE -no-pie -Wl,--dynamic-linker=${dir}/ld-linux.so.2
    -Wl,--disable-new-dtags,-rpath,${dir} -Wl,--allow-shlib-undefined)
endmacro()
# -O2 to compare with the console's build: HOST_CMAKE=-DHOST_OPT=-O2 HOST_BUILD=build-o2 port/host/build.sh
set(HOST_OPT -O1 CACHE STRING "")
set(HOST_STATIC -static)
if(HOST_RENDER STREQUAL "gl")
  list(APPEND STUB_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/gl/egl.c ${DEP}/glad/src/glad.c ${SRC}/game6.4g/D3DGlide/glide_gl.c)
  set(HOST_STATIC "")
elseif(HOST_RENDER)
  list(APPEND STUB_SOURCES ${RENDER}/glide_vk.c ${RENDER}/mips.c)
  if(CMAKE_SYSTEM_PROCESSOR STREQUAL "ppc")
    list(APPEND STUB_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/vk/pipe.c)
  else()
    list(APPEND STUB_SOURCES ${RENDER}/gpu_vk.c ${SHADER_DIR}/glide_shaders.c)
    set(HOST_STATIC "")
    add_executable(gpu-server vk/server.c ${RENDER}/gpu_vk.c ${SHADER_DIR}/glide_shaders.c)
    target_include_directories(gpu-server PRIVATE ${VULKAN_INCLUDES} vk)
    target_compile_definitions(gpu-server PRIVATE HOST_VK)
    target_compile_options(gpu-server PRIVATE -O2 -g -fno-pie)
    target_link_libraries(gpu-server PRIVATE ${VK_LIBS}/libvulkan.so.1 m)
    link_with_libs(gpu-server ${VK_LIBS})
  endif()
endif()

add_executable(redriver-host ${GAME_SOURCES} ${STUB_SOURCES})
option(HOST_ALIGN "list the accesses at misaligned addresses (align.c)")
if(HOST_ALIGN)
  target_sources(redriver-host PRIVATE align.c)
  target_compile_options(redriver-host PRIVATE -fsanitize=alignment)
endif()
if(HOST_RENDER STREQUAL "vk")
  target_include_directories(redriver-host PRIVATE ${VULKAN_INCLUDES})
  target_compile_definitions(redriver-host PRIVATE HOST_VK)
  if(NOT HOST_STATIC)
    target_link_libraries(redriver-host PRIVATE ${VK_LIBS}/libvulkan.so.1)
    link_with_libs(redriver-host ${VK_LIBS})
  endif()
elseif(HOST_RENDER STREQUAL "gl")
  target_link_libraries(redriver-host PRIVATE ${GL_LIBS}/libEGL.so.1)
  target_link_options(redriver-host PRIVATE -Wl,--wrap=gladLoadGLLoader)
  link_with_libs(redriver-host ${GL_LIBS})
endif()
target_include_directories(redriver-host PRIVATE ${GAME_INCLUDES} ${CMAKE_CURRENT_SOURCE_DIR}/stubs
  ${CMAKE_CURRENT_SOURCE_DIR}/../common ${CMAKE_CURRENT_SOURCE_DIR}/../audio)
target_compile_definitions(redriver-host PRIVATE ${GAME_DEFINITIONS})
target_compile_options(redriver-host PRIVATE ${GAME_OPTIONS} -g ${HOST_OPT} -fno-pie
  -funwind-tables -fasynchronous-unwind-tables)
# The game's file names are Windows ones: stubs/paths.c finds the files.
target_link_options(redriver-host PRIVATE ${HOST_STATIC} -no-pie
  -Wl,--wrap=fopen,--wrap=fopen64,--wrap=remove,--wrap=rename,--wrap=mkdir,--wrap=signal,--wrap=ResetViewport,--wrap=DrawCarShine)
target_link_libraries(redriver-host PRIVATE m pthread)
