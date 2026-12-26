# The game's sources and how they are compiled, for every build of the port.
set(SRC ${CMAKE_CURRENT_LIST_DIR}/../src_rebuild)
set(DEP ${SRC}/dependency)

file(GLOB_RECURSE GAME_SOURCES CONFIGURE_DEPENDS ${SRC}/game6.4g/*.c ${SRC}/game6.4g/*.cpp)
# The OpenGL device: each build has its own.
list(REMOVE_ITEM GAME_SOURCES ${SRC}/game6.4g/D3DGlide/glide_gl.c)
list(APPEND GAME_SOURCES ${DEP}/stb/stb_vorbis.c)

# The 3Dfx headers are upper case in the repository and included in lower case.
set(CASE_DIR ${CMAKE_CURRENT_BINARY_DIR}/case)
file(MAKE_DIRECTORY ${CASE_DIR})
foreach(h 3dfx fxdll fxglob fxos sst1vid)
  string(TOUPPER ${h} H)
  file(CREATE_LINK ${DEP}/glideSDK/glide2x/include/${H}.H ${CASE_DIR}/${h}.h SYMBOLIC)
endforeach()

set(GAME_INCLUDES ${CMAKE_CURRENT_LIST_DIR}/compat ${CASE_DIR} ${SRC}/game6.4g ${DEP}
  ${DEP}/glideSDK/glide2x/include ${DEP}/SDL2/include ${DEP}/openal-soft/include ${DEP}/glad/include)
set(GAME_DEFINITIONS SDL_MAIN_HANDLED NDEBUG)
# -funsigned-char: as the original build (the opposite of Driver 2).
# -frounding-math -ffp-contract=off: the game rounds toward zero (asmmath.c).
# -ftrivial-auto-var-init=zero: the game draws and computes with a few locals it never sets.
set(GAME_OPTIONS -ftrivial-auto-var-init=zero -fpermissive -w -funsigned-char -fcommon -fno-strict-aliasing -fwrapv
  -Wno-multichar -frounding-math -ffp-contract=off
  "SHELL:-include ${CMAKE_CURRENT_LIST_DIR}/compat/compat.h")
