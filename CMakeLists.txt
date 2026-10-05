cmake_minimum_required(VERSION 3.25)
project(tgg-melee LANGUAGES C CXX)

# Optimized with debug info unless asked otherwise, so the build type, not
# the -O2 Nix's fortify hardening adds, decides how the game is compiled.
# RelWithDebInfo keeps assertions (aurora's assert()s) on: no -DNDEBUG.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING
        "Debug, Release, RelWithDebInfo or MinSizeRel" FORCE)
endif()
foreach(lang C CXX)
    string(REPLACE "-DNDEBUG" "" CMAKE_${lang}_FLAGS_RELWITHDEBINFO
        "${CMAKE_${lang}_FLAGS_RELWITHDEBINFO}")
endforeach()

set(CMAKE_C_STANDARD 17)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
enable_testing()

set(AURORA_ENABLE_DVD ON CACHE BOOL "" FORCE)
set(AURORA_ENABLE_CARD ON CACHE BOOL "" FORCE)
set(AURORA_ENABLE_TESTS OFF CACHE BOOL "" FORCE)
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
# The console's own math (MSL), which the game computes with on PC too, as
# melee_sinf and the rest (host/compat/melee_math.h): the same functions,
# and the same bits, on every platform
target_sources(melee PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/game/src/MSL/math.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/game/src/MSL/math_1.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/game/src/MSL/math_data.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/game/src/MSL/trigf.c")

# The converter (host/convert, a Rust staticlib over game/tools/dat-cli).
# A custom target runs cargo, which decides what to rebuild; it needs no
# extra download in the way a CMake-Rust integration like corrosion does,
# and the build is one cargo command whose own cache applies.
find_program(CARGO cargo REQUIRED)
set(TGG_CONVERT_TARGET_DIR "${CMAKE_BINARY_DIR}/cargo")
set(TGG_CONVERT_LIB "${TGG_CONVERT_TARGET_DIR}/release/libtgg_convert.a")
add_custom_target(tgg_convert_cargo
    COMMAND ${CARGO} build --release --locked
        --manifest-path "${CMAKE_CURRENT_SOURCE_DIR}/host/convert/Cargo.toml"
        --target-dir "${TGG_CONVERT_TARGET_DIR}"
    BYPRODUCTS "${TGG_CONVERT_LIB}"
    COMMENT "Building the converter library"
    USES_TERMINAL)
add_library(tgg_convert STATIC IMPORTED GLOBAL)
set_target_properties(tgg_convert PROPERTIES
    IMPORTED_LOCATION "${TGG_CONVERT_LIB}"
    INTERFACE_INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/host/convert"
    INTERFACE_LINK_LIBRARIES "pthread;dl;m")
add_dependencies(tgg_convert tgg_convert_cargo)

# What the converter runs from, installed beside the binary: the compact
# types file (`melee-dat types export` of the decomp's DWARF build) and
# dat_symbols.txt. The types come from, in order, -DTGG_TYPES_FILE=<types.bin>,
# or an export of the ELF in -DMELEE_DWARF_ELF (or $MELEE_DWARF_ELF, else this
# tree's own game/build/melee-dwarf), made with melee-dat built from game/
# here. `ninja dwarf` (`nix build ./game#melee-dwarf`) makes the ELF from this
# tree's sources; rebuild it after changing types. Without either, the build
# works but the port can't convert.
set(TGG_TYPES_FILE "" CACHE FILEPATH "A types.bin from melee-dat types export")
set(TGG_OWN_DWARF "${CMAKE_CURRENT_SOURCE_DIR}/game/build/melee-dwarf/melee.elf")
if(DEFINED ENV{MELEE_DWARF_ELF})
    set(TGG_DEFAULT_DWARF "$ENV{MELEE_DWARF_ELF}")
else()
    set(TGG_DEFAULT_DWARF "${TGG_OWN_DWARF}")
endif()
set(MELEE_DWARF_ELF "${TGG_DEFAULT_DWARF}" CACHE FILEPATH
    "The decomp's DWARF build (melee.elf), to export the types from")
if(MELEE_DWARF_ELF AND NOT MELEE_DWARF_ELF STREQUAL TGG_OWN_DWARF)
    message(WARNING "The converter's types come from ${MELEE_DWARF_ELF}, not this "
        "tree's own DWARF build, so type changes here won't reach the pack. "
        "Reconfigure with -UMELEE_DWARF_ELF to use ${TGG_OWN_DWARF}.")
endif()
set(TGG_SYMBOLS_SRC "${CMAKE_CURRENT_SOURCE_DIR}/game/config/GALE01/dat_symbols.txt")
set(TGG_DATA_FILES "${CMAKE_BINARY_DIR}/dat_symbols.txt")
add_custom_command(OUTPUT "${CMAKE_BINARY_DIR}/dat_symbols.txt"
    COMMAND ${CMAKE_COMMAND} -E copy "${TGG_SYMBOLS_SRC}" "${CMAKE_BINARY_DIR}/dat_symbols.txt"
    DEPENDS "${TGG_SYMBOLS_SRC}")
if(TGG_TYPES_FILE)
    add_custom_command(OUTPUT "${CMAKE_BINARY_DIR}/types.bin"
        COMMAND ${CMAKE_COMMAND} -E copy "${TGG_TYPES_FILE}" "${CMAKE_BINARY_DIR}/types.bin"
        DEPENDS "${TGG_TYPES_FILE}")
    list(APPEND TGG_DATA_FILES "${CMAKE_BINARY_DIR}/types.bin")
elseif(MELEE_DWARF_ELF)
    add_custom_target(tgg_dwarf_stamp
        COMMAND ${CMAKE_COMMAND} -DELF=${MELEE_DWARF_ELF}
            -DSTAMP=${CMAKE_BINARY_DIR}/melee-dwarf.path
            -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/game/src
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/DwarfStamp.cmake
        BYPRODUCTS "${CMAKE_BINARY_DIR}/melee-dwarf.path")
    set(MELEE_DAT_TARGET_DIR "${CMAKE_BINARY_DIR}/cargo-melee-dat")
    set(MELEE_DAT "${MELEE_DAT_TARGET_DIR}/release/melee-dat")
    file(GLOB_RECURSE MELEE_DAT_SOURCES CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/game/tools/dat-cli/*.rs"
        "${CMAKE_CURRENT_SOURCE_DIR}/game/tools/dat-cli/Cargo.toml")
    add_custom_command(OUTPUT "${MELEE_DAT}"
        COMMAND ${CARGO} build --release --locked -p melee-dat
            --manifest-path "${CMAKE_CURRENT_SOURCE_DIR}/game/Cargo.toml"
            --target-dir "${MELEE_DAT_TARGET_DIR}"
        DEPENDS ${MELEE_DAT_SOURCES}
        COMMENT "Building melee-dat"
        USES_TERMINAL)
    add_custom_command(OUTPUT "${CMAKE_BINARY_DIR}/types.bin"
        COMMAND "${MELEE_DAT}" types export
            --dwarf "${MELEE_DWARF_ELF}" --symbols "${TGG_SYMBOLS_SRC}"
            -o "${CMAKE_BINARY_DIR}/types.bin"
        DEPENDS "${MELEE_DAT}" "${CMAKE_BINARY_DIR}/melee-dwarf.path"
            "${TGG_SYMBOLS_SRC}"
        COMMENT "Exporting the types")
    list(APPEND TGG_DATA_FILES "${CMAKE_BINARY_DIR}/types.bin")
else()
    message(WARNING "No types for the converter: pass -DMELEE_DWARF_ELF=<melee.elf> "
        "(nix build ./game#melee-dwarf) or -DTGG_TYPES_FILE=<types.bin>. The port "
        "will not run without types.bin beside it or $TGG_TYPES.")
endif()
add_custom_target(tgg_data ALL DEPENDS ${TGG_DATA_FILES})
if(TARGET tgg_dwarf_stamp)
    add_dependencies(tgg_data tgg_dwarf_stamp)
endif()
# The DWARF build of this tree's game sources, which the types come from
add_custom_target(dwarf
    COMMAND nix build "${CMAKE_CURRENT_SOURCE_DIR}/game#melee-dwarf"
        -o "${CMAKE_CURRENT_SOURCE_DIR}/game/build/melee-dwarf"
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    COMMENT "Building the DWARF build of game/ (nix only sees files git tracks)"
    USES_TERMINAL)

# The bounds of the game's data and bss: each a one-object library, linked
# just before and just after the game's objects (host/game_begin.c)
add_library(tgg_game_begin STATIC host/game_begin.c)
add_library(tgg_game_end STATIC host/game_end.c)

add_executable(tgg-melee
    host/archives.c
    host/disc.c
    host/dol.c
    host/input_script.c
    host/main.c
    host/mods.c
    host/parallel.c
    host/paths.c
    host/synctest.c
    host/sdk/audio.c
    host/sdk/clock.cpp
    host/sdk/gx.cpp
    host/sdk/misc.c
    host/sdk/os.c
    host/sdk/pad.c
    host/sdk/thp.c
    host/sdk/vi.c
    host/sdk/vtxarray.c)
target_include_directories(tgg-melee PRIVATE ${PORT_INCLUDES})
target_link_libraries(tgg-melee PRIVATE
    -Wl,--whole-archive tgg_game_begin melee tgg_game_end -Wl,--no-whole-archive
    melee_game_headers
    aurora::main aurora::core aurora::gx aurora::gd aurora::vi aurora::pad
    aurora::si aurora::thp aurora::mtx aurora::os aurora::dvd aurora::card
    tgg_convert
    ${AURORA_SDL3_TARGET}
    m)
# aurora's prebuilt nod is a Rust staticlib too, so two copies of Rust's
# std meet in the link and both define the unmangled rust_eh_personality
# (and the allocator shims, which both forward to malloc). Keep the first.
target_link_options(tgg-melee PRIVATE -Wl,--allow-multiple-definition)
add_dependencies(tgg-melee tgg_data)

# The release's version, shown by --version and written to the SDK. Release
# builds (scripts/release.sh) set it from the tag.
set(TGG_VERSION "dev" CACHE STRING "The version this build reports")

# An executable for other Linux distributions (scripts/release.sh): it needs
# glibc 2.34 or later and libgcc_s from the system, and nothing else: the C++
# runtime is linked in. Calls to glibc functions newer than 2.34 go
# to their older versions (host/glibc_compat.c).
option(TGG_PORTABLE "Build an executable that runs on other Linux distributions" OFF)
if(TGG_PORTABLE)
    target_sources(tgg-melee PRIVATE host/glibc_compat.c)
    set(TGG_GLIBC_WRAPPED
        acosf acoshf asinf atan2f atanhf coshf log10f sinhf cosh sinh
        __isoc23_strtol __isoc23_strtoll __isoc23_strtoul __isoc23_strtoull
        __isoc23_wcstol __isoc23_sscanf __isoc23_fscanf __isoc23_vsscanf
        strlcpy strlcat wcslcpy wcslcat arc4random pidfd_spawnp pidfd_getpid)
    list(TRANSFORM TGG_GLIBC_WRAPPED PREPEND "-Wl,--wrap=")
    target_link_options(tgg-melee PRIVATE ${TGG_GLIBC_WRAPPED}
        -static-libstdc++)
endif()

# Mods (mods/): the game is compiled so mods can hook it, the executable
# loads them and exports what they link against, and the build writes the
# SDK they build against to tgg-melee-sdk/.
add_subdirectory(mods)
file(GLOB TGG_BUILTIN_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/mods/builtin/*.c")
tgg_mod_game(melee tgg-melee NAME tgg-melee VERSION "${TGG_VERSION}"
    SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/game/src"
    DOCS "${CMAKE_CURRENT_SOURCE_DIR}/docs"
    BUILTIN ${TGG_BUILTIN_SOURCES}
    PRIVATE_INCLUDES ${PORT_INCLUDES})

# The example mods build against the SDK as their own projects would.
foreach(example damage-log lcancel-trainer landing-lag-x2 template)
    add_test(NAME example-${example}
        COMMAND ${CMAKE_CTEST_COMMAND} --build-and-test
            "${CMAKE_CURRENT_SOURCE_DIR}/mods/examples/${example}"
            "${CMAKE_BINARY_DIR}/examples/${example}"
            --build-generator "${CMAKE_GENERATOR}"
            --build-options "-DTGG_SDK=${CMAKE_BINARY_DIR}/tgg-melee-sdk"
                "-DTGG_MODS_DIR=${CMAKE_BINARY_DIR}/examples/mods")
endforeach()

install(TARGETS tgg-melee RUNTIME DESTINATION bin)
install(FILES ${TGG_DATA_FILES} DESTINATION bin)
