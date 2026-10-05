cmake_minimum_required(VERSION 3.25)
project(tgg-melee LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(AURORA_ENABLE_DVD ON CACHE BOOL "" FORCE)
set(AURORA_ENABLE_CARD ON CACHE BOOL "" FORCE)
add_subdirectory(extern/aurora EXCLUDE_FROM_ALL)

# The game, from the decompilation: game/cmake/MeleeConfig.cmake defines the
# `melee` library against aurora's headers
set(AURORA_SRC "${CMAKE_CURRENT_SOURCE_DIR}/extern/aurora" CACHE PATH "" FORCE)
include(game/cmake/MeleeConfig.cmake)
# Stage OnDemoInit callbacks are declared with bool and stored as int
# (doldecomp/melee#3300 fixes the types); GCC 14+ makes that an error
target_compile_options(melee PRIVATE -Wno-error=incompatible-pointer-types)
# The game's bool is an int (host/compat/stdbool.h)
target_include_directories(melee BEFORE PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/host/compat)
# The decompilation relies on GameCube compiler behavior that GCC treats as
# undefined: float/int pointer punning, signed wraparound, and locals read
# before assignment. These keep GCC from exploiting it, and the game's
# float math stays unfused so peers on different CPUs compute the same frames.
target_compile_options(melee PRIVATE
    -fno-strict-aliasing
    -fwrapv
    -ftrivial-auto-var-init=zero
    -ffp-contract=off
    -fno-fast-math)

# Port-only SDK entry points the game calls (host/sdk/*). host/dolphin/thp/
# thp.h forwards to the decomp's own THP header, which differs from
# aurora's, without putting the decomp's whole SDK header directory on
# the include path.
set(PORT_INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/host")
target_include_directories(melee PRIVATE ${PORT_INCLUDES})

# Files MeleeConfig.cmake's EXCLUSIONS drops; each one compiles here now
target_sources(melee PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/game/src/melee/db/dberror.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/game/src/melee/gm/gmmain.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/game/src/melee/lb/lb_0195.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/game/src/melee/lb/lb_01F8.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/game/src/melee/lb/lbcardnew.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/game/src/melee/lb/lbmthp.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/game/src/sysdolphin/baselib/debug.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/game/src/sysdolphin/baselib/debugconsole_main.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/game/src/sysdolphin/baselib/fog.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/game/src/sysdolphin/baselib/hsd_3915.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/game/src/sysdolphin/baselib/pobj.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/game/src/sysdolphin/baselib/sislib_font.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/game/src/sysdolphin/baselib/video.c")

add_executable(tgg-melee
    host/archives.c
    host/dol.c
    host/input_script.c
    host/main.c
    host/sdk/audio.c
    host/sdk/gx.cpp
    host/sdk/misc.c
    host/sdk/os.c
    host/sdk/pad.c
    host/sdk/thp.c
    host/sdk/vi.c
    host/sdk/vtxarray.c)
target_include_directories(tgg-melee PRIVATE ${PORT_INCLUDES})
target_link_libraries(tgg-melee PRIVATE
    -Wl,--whole-archive melee -Wl,--no-whole-archive
    melee_game_headers
    aurora::main aurora::core aurora::gx aurora::gd aurora::vi aurora::pad
    aurora::si aurora::thp aurora::mtx aurora::os aurora::dvd aurora::card
    ${AURORA_SDL3_TARGET}
    m)
