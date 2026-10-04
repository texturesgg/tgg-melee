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

add_executable(tgg-melee
    host/archives.c
    host/main.c
    host/sdk/audio.c
    host/sdk/misc.c
    host/sdk/os.c
    host/sdk/vi.c)
target_include_directories(tgg-melee PRIVATE host)
target_link_libraries(tgg-melee PRIVATE
    -Wl,--whole-archive melee -Wl,--no-whole-archive
    melee_game_headers
    aurora::main aurora::core aurora::gx aurora::gd aurora::vi aurora::pad
    aurora::si aurora::mtx aurora::os aurora::dvd aurora::card
    m)
