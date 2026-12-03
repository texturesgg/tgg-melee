cmake_minimum_required(VERSION 3.25)
project(tgg-melee LANGUAGES C CXX)

# Optimized with debug info unless asked otherwise, so the build type, not
# the -O2 Nix's fortify hardening adds, decides how the game is compiled.
# RelWithDebInfo keeps assertions on: no -DNDEBUG.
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

# SDL3 (windowing, GPU, audio, gamepads, filesystem IO)
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/Sdl3.cmake")

if(NOT TARGET PNG::PNG)
    find_package(PNG QUIET)
    if(NOT TARGET PNG::PNG)
        include(FetchContent)
        if(NOT TARGET ZLIB::ZLIB)
            find_package(ZLIB QUIET)
            if(NOT TARGET ZLIB::ZLIB)
                set(_tgg_saved_build_testing "${BUILD_TESTING}")
                set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
                set(WITH_GTEST OFF CACHE BOOL "" FORCE)
                set(SKIP_INSTALL_ALL ON CACHE BOOL "" FORCE)
                set(ZLIB_COMPAT ON CACHE BOOL "" FORCE)
                FetchContent_Declare(tgg_zlib
                    URL https://github.com/zlib-ng/zlib-ng/archive/refs/tags/2.3.3.tar.gz
                    URL_HASH SHA256=f9c65aa9c852eb8255b636fd9f07ce1c406f061ec19a2e7d508b318ca0c907d1
                    PATCH_COMMAND ${CMAKE_COMMAND} -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/PatchZlib.cmake"
                    DOWNLOAD_EXTRACT_TIMESTAMP FALSE
                    EXCLUDE_FROM_ALL)
                FetchContent_MakeAvailable(tgg_zlib)
                set(BUILD_TESTING "${_tgg_saved_build_testing}" CACHE BOOL "" FORCE)
                if(TARGET zlib-ng-static)
                    add_library(ZLIB::ZLIB ALIAS zlib-ng-static)
                else()
                    add_library(ZLIB::ZLIB ALIAS zlib-ng)
                endif()
                file(WRITE "${CMAKE_FIND_PACKAGE_REDIRECTS_DIR}/ZLIBConfig.cmake"
                    "set(ZLIB_FOUND TRUE)\n"
                    "set(ZLIB_INCLUDE_DIR \"${tgg_zlib_SOURCE_DIR}\")\n"
                    "set(ZLIB_INCLUDE_DIRS \"${tgg_zlib_BINARY_DIR};${tgg_zlib_SOURCE_DIR}\")\n"
                    "set(ZLIB_LIBRARIES ZLIB::ZLIB)\n"
                )
            endif()
        endif()
        set(PNG_SHARED OFF CACHE BOOL "" FORCE)
        set(PNG_TESTS OFF CACHE BOOL "" FORCE)
        set(PNG_TOOLS OFF CACHE BOOL "" FORCE)
        FetchContent_Declare(tgg_png
            URL https://github.com/pnggroup/libpng/archive/refs/tags/v1.6.58.tar.gz
            URL_HASH SHA256=A9D4DF463D36A6E5F9C29BD6F4967312D17E996C1854F3511F833924EB1993CF
            DOWNLOAD_EXTRACT_TIMESTAMP FALSE
            EXCLUDE_FROM_ALL)
        FetchContent_MakeAvailable(tgg_png)
        add_library(PNG::PNG ALIAS png_static)
    endif()
endif()

find_program(TGG_PYTHON3 python3 REQUIRED)
find_program(TGG_GLSLANG glslangValidator REQUIRED)
find_program(TGG_SPIRV_CROSS spirv-cross REQUIRED)
find_program(TGG_DXC dxc REQUIRED)
set(TGG_GFX_SHADERS
    "${CMAKE_CURRENT_SOURCE_DIR}/host/gfx/shaders/smoke.vert"
    "${CMAKE_CURRENT_SOURCE_DIR}/host/gfx/shaders/smoke.frag"
    "${CMAKE_CURRENT_SOURCE_DIR}/host/gfx/shaders/gx.vert"
    "${CMAKE_CURRENT_SOURCE_DIR}/host/gfx/shaders/gx.frag"
    "${CMAKE_CURRENT_SOURCE_DIR}/host/gfx/shaders/present.vert"
    "${CMAKE_CURRENT_SOURCE_DIR}/host/gfx/shaders/present.frag"
    "${CMAKE_CURRENT_SOURCE_DIR}/host/gfx/shaders/clear.vert"
    "${CMAKE_CURRENT_SOURCE_DIR}/host/gfx/shaders/clear.frag"
    "${CMAKE_CURRENT_SOURCE_DIR}/host/gfx/shaders/copy_tex.frag"
    "${CMAKE_CURRENT_SOURCE_DIR}/host/gfx/shaders/ui2d.vert"
    "${CMAKE_CURRENT_SOURCE_DIR}/host/gfx/shaders/ui2d.frag")
set(TGG_GFX_SHADERS_H "${CMAKE_BINARY_DIR}/generated/tgg_shaders.h")
add_custom_command(
    OUTPUT "${TGG_GFX_SHADERS_H}"
    COMMAND "${TGG_PYTHON3}" "${CMAKE_CURRENT_SOURCE_DIR}/host/gfx/shaders/compile.py"
        --out "${TGG_GFX_SHADERS_H}"
        --glslang "${TGG_GLSLANG}"
        --spirv-cross "${TGG_SPIRV_CROSS}"
        --dxc "${TGG_DXC}"
        --variant "gx_ztex_frag=${CMAKE_CURRENT_SOURCE_DIR}/host/gfx/shaders/gx.frag:GX_ZTEX=1"
        ${TGG_GFX_SHADERS}
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/host/gfx/shaders/compile.py" ${TGG_GFX_SHADERS}
    COMMENT "Compiling host/gfx shaders (SPIR-V, MSL, DXIL)")
add_library(tgg_gpu_sdl STATIC
    host/gfx/gpu_device.c
    host/gfx/gpu_frame.c
    host/gfx/gpu_smoke.c
    "${TGG_GFX_SHADERS_H}")
target_include_directories(tgg_gpu_sdl PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/host/gfx"
    "${CMAKE_BINARY_DIR}/generated")
target_link_libraries(tgg_gpu_sdl PUBLIC ${TGG_SDL3_TARGET})

add_executable(tgg-gfx-smoke host/gfx/smoke_main.c)
target_link_libraries(tgg-gfx-smoke PRIVATE tgg_gpu_sdl ${TGG_SDL3_TARGET})
tgg_copy_runtime_dlls(tgg-gfx-smoke)
add_test(NAME gfx-smoke COMMAND tgg-gfx-smoke)

# The game, from the decompilation: game/cmake/MeleeConfig.cmake reads
# ${AURORA_SRC}/include for the Dolphin C SDK headers (host/sdk/include).
set(AURORA_SRC "${CMAKE_CURRENT_SOURCE_DIR}/host/sdk" CACHE PATH "" FORCE)
include(game/cmake/MeleeConfig.cmake)
# Stage OnDemoInit callbacks are declared with bool and stored as int
# (doldecomp/melee#3300 fixes the types); GCC 14+ makes that an error
target_compile_options(melee PRIVATE -Wno-error=incompatible-pointer-types)
# The game's bool is an int (host/compat/stdbool.h)
target_include_directories(melee BEFORE PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/host/compat)
# The decompilation relies on GameCube compiler behavior that GCC treats as
# undefined: float/int pointer punning, signed wraparound, and locals read
# before assignment. These keep GCC from exploiting it.
#
# Floating-point math matches the console's bit for bit. The GameCube compiler
# fuses some multiply-adds into one instruction, rounded once (fmadds); the
# source marks each of those with FMADD and its siblings (Runtime/platform.h),
# and GCC fuses nothing else (-ffp-contract=off). Nor does it vectorize, which
# the console doesn't either and which would hide the operations from
# scripts/fp-parity.py, the check of each function against the console's. FMA
# instructions make every fused result the same on every CPU. The port needs
# an x86-64 CPU with FMA (Intel Haswell, AMD Piledriver and later); main()
# says so on one without.
target_compile_options(melee PRIVATE
    -fno-strict-aliasing
    -fwrapv
    -ftrivial-auto-var-init=zero
    -ffp-contract=off
    -fno-tree-vectorize
    -fno-fast-math
    # sizeof on a table the registries turn into a pointer would quietly give
    # the pointer's size
    -Werror=sizeof-pointer-div)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64)$")
    target_compile_options(melee PRIVATE -mfma)
endif()
# Bit-fields laid out as on Linux and macOS, not as MSVC does, which MinGW GCC
# follows by default (cmake/toolchains/mingw-w64-x86_64.cmake); here so the
# SDK's options carry it to mods
if(WIN32)
    target_compile_options(melee PRIVATE -mno-ms-bitfields)
endif()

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
# HSD_Archive on the port: the decomp's archive.c builds to nothing for
# TARGET_PC. Part of the game, so mods find these as they would the console's.
target_sources(melee PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/host/hsd_archive.c")
# The console's own math (MSL), which the game computes with on PC too, as
# melee_sinf and the rest (host/compat/melee_math.h): the same functions,
# and the same bits, on every platform
target_sources(melee PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/game/src/MSL/math.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/game/src/MSL/math_1.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/game/src/MSL/math_data.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/game/src/MSL/trigf.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/host/compat/melee_sqrt.c")

# Host Rust staticlib: host/gfx bundling gc-mtx, gc-card, gc-iso, melee-replay,
# host/convert, host/support, and host/net so tgg-melee links a single Rust std
# on Linux, macOS, and Windows MinGW.
find_program(CARGO cargo REQUIRED)
set(TGG_CONVERT_TARGET_DIR "${CMAKE_BINARY_DIR}/cargo")
set(TGG_RUST_PACKAGE tgg-gfx)
set(TGG_RUST_LIB_NAME libtgg_gfx.a)
set(TGG_RUST_EXTRA_ARGS --features bundle-convert,bundle-support,bundle-net)
set(TGG_RUST_COMMENT "Building host Rust library (tgg-gfx + gc-mtx + gc-card + gc-iso + melee-pack + melee-replay + melee-handoff + tgg-convert + tgg-support + tgg-net)")
execute_process(
    COMMAND "${TGG_PYTHON3}" -c
        "import json, os, subprocess, sys; d = json.loads(subprocess.check_output([sys.argv[1], 'metadata', '--locked', '--manifest-path', sys.argv[2], '--format-version', '1'], text=True)); by_name = {x['name']: os.path.join(os.path.dirname(x['manifest_path']), 'include') for x in d['packages']}; print(';'.join(by_name[n] for n in ('melee-status', 'gc-card', 'gc-iso', 'melee-pack', 'melee-replay', 'melee-handoff')))"
        "${CARGO}" "${CMAKE_CURRENT_SOURCE_DIR}/host/Cargo.toml"
    OUTPUT_VARIABLE TGG_RUST_CRATE_INCLUDE_DIRS
    OUTPUT_STRIP_TRAILING_WHITESPACE
    COMMAND_ERROR_IS_FATAL ANY)
list(GET TGG_RUST_CRATE_INCLUDE_DIRS 0 TGG_MELEE_STATUS_INCLUDE_DIR)
list(GET TGG_RUST_CRATE_INCLUDE_DIRS 1 TGG_GC_CARD_INCLUDE_DIR)
list(GET TGG_RUST_CRATE_INCLUDE_DIRS 2 TGG_GC_ISO_INCLUDE_DIR)
list(GET TGG_RUST_CRATE_INCLUDE_DIRS 3 TGG_MELEE_PACK_INCLUDE_DIR)
list(GET TGG_RUST_CRATE_INCLUDE_DIRS 4 TGG_MELEE_REPLAY_INCLUDE_DIR)
list(GET TGG_RUST_CRATE_INCLUDE_DIRS 5 TGG_MELEE_HANDOFF_INCLUDE_DIR)
if(NOT EXISTS "${TGG_MELEE_STATUS_INCLUDE_DIR}/melee_status.h")
    message(FATAL_ERROR "melee-status include directory missing melee_status.h: ${TGG_MELEE_STATUS_INCLUDE_DIR}")
endif()
if(NOT EXISTS "${TGG_GC_CARD_INCLUDE_DIR}/gc_card.h")
    message(FATAL_ERROR "gc-card include directory missing gc_card.h: ${TGG_GC_CARD_INCLUDE_DIR}")
endif()
if(NOT EXISTS "${TGG_GC_ISO_INCLUDE_DIR}/gc_iso.h")
    message(FATAL_ERROR "gc-iso include directory missing gc_iso.h: ${TGG_GC_ISO_INCLUDE_DIR}")
endif()
if(NOT EXISTS "${TGG_MELEE_PACK_INCLUDE_DIR}/melee_pack.h")
    message(FATAL_ERROR "melee-pack include directory missing melee_pack.h: ${TGG_MELEE_PACK_INCLUDE_DIR}")
endif()
if(NOT EXISTS "${TGG_MELEE_REPLAY_INCLUDE_DIR}/melee_replay.h")
    message(FATAL_ERROR "melee-replay include directory missing melee_replay.h: ${TGG_MELEE_REPLAY_INCLUDE_DIR}")
endif()
if(NOT EXISTS "${TGG_MELEE_HANDOFF_INCLUDE_DIR}/melee_handoff.h")
    message(FATAL_ERROR "melee-handoff include directory missing melee_handoff.h: ${TGG_MELEE_HANDOFF_INCLUDE_DIR}")
endif()
if(WIN32)
    # the windows dev shell gives a rustc with std for x86_64-pc-windows-gnu
    set(TGG_RUST_TARGET x86_64-pc-windows-gnu)
    set(TGG_CONVERT_LIB "${TGG_CONVERT_TARGET_DIR}/${TGG_RUST_TARGET}/release/${TGG_RUST_LIB_NAME}")
    set(TGG_CONVERT_CARGO_ENV
        "RUSTC=$ENV{TGG_MINGW_RUSTC}"
        "CARGO_TARGET_X86_64_PC_WINDOWS_GNU_LINKER=${CMAKE_C_COMPILER}"
        "CC_x86_64_pc_windows_gnu=${CMAKE_C_COMPILER}"
        "AR_x86_64_pc_windows_gnu=${CMAKE_AR}")
    set(TGG_CONVERT_CARGO_ARGS --target ${TGG_RUST_TARGET})
else()
    set(TGG_CONVERT_LIB "${TGG_CONVERT_TARGET_DIR}/release/${TGG_RUST_LIB_NAME}")
endif()
add_custom_target(tgg_convert_cargo
    COMMAND ${CMAKE_COMMAND} -E env ${TGG_CONVERT_CARGO_ENV}
        ${CARGO} build --release --locked ${TGG_CONVERT_CARGO_ARGS}
        --manifest-path "${CMAKE_CURRENT_SOURCE_DIR}/host/Cargo.toml"
        -p ${TGG_RUST_PACKAGE} ${TGG_RUST_EXTRA_ARGS}
        --target-dir "${TGG_CONVERT_TARGET_DIR}"
    BYPRODUCTS "${TGG_CONVERT_LIB}"
    COMMENT "${TGG_RUST_COMMENT}"
    USES_TERMINAL)
if(WIN32)
    # What Rust's std for windows-gnu + tgg-net (iphlpapi, crypt32) link
    set(TGG_CONVERT_SYSTEM_LIBS ws2_32 iphlpapi crypt32 userenv ntdll bcrypt advapi32 kernel32 synchronization m)
elseif(APPLE)
    set(TGG_CONVERT_SYSTEM_LIBS pthread dl m "-framework Security" "-framework CoreFoundation")
else()
    set(TGG_CONVERT_SYSTEM_LIBS "pthread;dl;m")
endif()
add_library(tgg_convert STATIC IMPORTED GLOBAL)
set_target_properties(tgg_convert PROPERTIES
    IMPORTED_LOCATION "${TGG_CONVERT_LIB}"
    INTERFACE_INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/host/convert;${CMAKE_CURRENT_SOURCE_DIR}/host/support;${TGG_MELEE_STATUS_INCLUDE_DIR};${TGG_GC_CARD_INCLUDE_DIR};${TGG_GC_ISO_INCLUDE_DIR};${TGG_MELEE_PACK_INCLUDE_DIR};${TGG_MELEE_REPLAY_INCLUDE_DIR};${TGG_MELEE_HANDOFF_INCLUDE_DIR}"
    INTERFACE_COMPILE_DEFINITIONS "MELEE_STATUS_STATIC=1;GC_CARD_STATIC=1;GC_ISO_STATIC=1;MELEE_PACK_STATIC=1;MELEE_REPLAY_STATIC=1;MELEE_HANDOFF_STATIC=1"
    INTERFACE_LINK_LIBRARIES "${TGG_CONVERT_SYSTEM_LIBS}")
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
            --dwarf "${MELEE_DWARF_ELF}" -o "${CMAKE_BINARY_DIR}/types.bin"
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
    host/aram.c
    host/archives.c
    host/audio_out.c
    host/boot.c
    host/bridge.c
    host/control.c
    host/clean.c
    host/draw.c
    host/files.c
    host/frame_stats.c
    host/hotload.c
    host/input.c
    host/dol.c
    host/input_script.c
    host/main.c
    host/companion.c
    host/parallel.c
    host/pads.c
    host/paths.c
    host/prefs.c
    host/replay.c
    host/restart.c
    host/account.c
    host/rollback.c
    host/screen.c
    host/mods_page.c
    host/menu.c
    host/online.c
    host/snapshot.c
    host/sound_play.c
    host/registry.c
    host/saves.c
    host/items.c
    host/session.c
    host/sdk/ar.c
    host/sdk/audio.c
    host/sdk/clock.c
    host/sdk/mem.c
    host/sdk/misc.c
    host/sdk/os.c
    host/sdk/pad.c
    host/sdk/thp.c
    host/sdk/vi.c
    host/state.c
    host/track.c
    host/synctest.c)
target_include_directories(tgg-melee PRIVATE ${PORT_INCLUDES})
if(WIN32)
    target_sources(tgg-melee PRIVATE host/platform_win32.c)
    # Winsock, the adapter list, secure random bytes and the root store, for
    # tgg/net.h (host/net)
    target_link_libraries(tgg-melee PRIVATE ws2_32 iphlpapi bcrypt crypt32)
else()
    target_sources(tgg-melee PRIVATE host/platform_posix.c)
endif()
if(APPLE)
    # Apple's linker loads a whole archive with -force_load, one at a time,
    # keeping the order
    set(TGG_GAME_ARCHIVES
        -Wl,-force_load,$<TARGET_FILE:tgg_game_begin>
        -Wl,-force_load,$<TARGET_FILE:melee>
        -Wl,-force_load,$<TARGET_FILE:tgg_game_end>)
    add_dependencies(tgg-melee tgg_game_begin melee tgg_game_end)
else()
    set(TGG_GAME_ARCHIVES
        -Wl,--whole-archive tgg_game_begin melee tgg_game_end -Wl,--no-whole-archive)
endif()
target_link_libraries(tgg-melee PRIVATE
    ${TGG_GAME_ARCHIVES}
    melee_game_headers
    tgg_convert
    tgg_gpu_sdl
    PNG::PNG
    ${TGG_SDL3_TARGET}
    m)
if(WIN32)
    # The GNU runtime is linked in; winpthreads is the static archive.
    target_link_options(tgg-melee PRIVATE -static-libgcc -static-libstdc++)
    target_link_libraries(tgg-melee PRIVATE -Wl,-Bstatic winpthread -Wl,-Bdynamic)
    tgg_copy_runtime_dlls(tgg-melee)
    # The compiler's thread runtime (libstdc++ calls it for std::thread and mutexes)
    if(DEFINED ENV{TGG_MINGW_MCFGTHREAD})
        add_custom_command(TARGET tgg-melee POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "$ENV{TGG_MINGW_MCFGTHREAD}/bin/libmcfgthread-2.dll" $<TARGET_FILE_DIR:tgg-melee>)
    endif()
endif()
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
target_sources(tgg-melee PRIVATE host/mods.c)
# The curated layer's table (mods/api/curated.json) makes its headers, the
# reference page and the list of what the port exports for it.
find_program(TGG_PYTHON python3 REQUIRED)
execute_process(COMMAND "${TGG_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/mods/api/gen.py"
                        "${CMAKE_CURRENT_SOURCE_DIR}/mods"
                COMMAND_ERROR_IS_FATAL ANY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/mods/api/curated.json" "${CMAKE_CURRENT_SOURCE_DIR}/mods/api/gen.py")
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/mods/api/exports.txt" TGG_CURATED_EXPORTS)
target_sources(tgg-melee PRIVATE host/curated.c)
# Script mods run on Luau (extern/luau, with our patches) and musl's
# math (extern/musl-math): mods/src/script.cpp, docs/scripts.md
add_subdirectory(extern/luau)
add_subdirectory(extern/musl-math)
add_subdirectory(mods)
# The SDK's tgg-script runs where the release's game does (TGG_PORTABLE above)
if(TGG_PORTABLE)
    target_sources(tgg-script PRIVATE host/glibc_compat.c)
    target_link_options(tgg-script PRIVATE ${TGG_GLIBC_WRAPPED} -static-libstdc++)
endif()
# The port's functions for scripts, apart from the game's compat headers
add_library(tgg_script_api OBJECT host/script_api.cpp host/script_mep.cpp)
target_include_directories(tgg_script_api PRIVATE host mods/include mods/src host/convert)
target_compile_definitions(tgg_script_api PRIVATE TGG_RUNTIME)
target_link_libraries(tgg_script_api PRIVATE tgg_luau)
target_link_libraries(tgg-melee PRIVATE tgg_script_api)
# A test build only: TGG_TEST_DIFFER=<call> makes that script call answer
# one more than it should on this machine, for the netplay desync report
option(TGG_TEST_DIFFER "Build the script call skew for the desync blame test" OFF)
if(TGG_TEST_DIFFER)
    target_compile_definitions(tgg_script_api PRIVATE TGG_TEST_DIFFER)
endif()
# The fuzz build (tools/script-fuzz/): AddressSanitizer and UBSan on what a
# script reaches (Luau, the script runtime and bindings, the curated layer,
# the bridge, drawing, the loader), not on the game itself
option(TGG_SANITIZE "Build the script layer with ASan and UBSan, for fuzzing" OFF)
if(TGG_SANITIZE)
    set(tgg_san -fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all
        -fno-omit-frame-pointer)
    foreach(t tgg_luau tgg_script tgg_script_api tgg_mods)
        target_compile_options(${t} PRIVATE ${tgg_san})
    endforeach()
    set_source_files_properties(host/curated.c host/bridge.c host/draw.c host/mods.c
        TARGET_DIRECTORY tgg-melee PROPERTIES COMPILE_OPTIONS "${tgg_san}")
    foreach(t tgg-melee tgg-script)
        target_link_options(${t} PRIVATE -fsanitize=address,undefined)
    endforeach()
endif()
tgg_mod_game(melee tgg-melee NAME tgg-melee VERSION "${TGG_VERSION}"
    SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/game/src"
    DOCS "${CMAKE_CURRENT_SOURCE_DIR}/docs"
    CONSOLE "${CMAKE_CURRENT_SOURCE_DIR}/game/config/GALE01"
    PRIVATE_INCLUDES ${PORT_INCLUDES}
    EXPORTS ${TGG_CURATED_EXPORTS}
        tgg_pad_process tgg_rollback_init tgg_frame tgg_rollback tgg_rollback_confirm
        tgg_frame_final tgg_frame_checksum tgg_frame_checksum_parts tgg_mod_set_id tgg_mod_set_names tgg_mod_set_versions
        tgg_mod_set_all tgg_mod_set_display tgg_mod_set_profile tgg_restart_with tgg_restart_poll
        tgg_restart_trust tgg_restart_cancel tgg_restarted tgg_restart_back tgg_game_build
        tgg_match_to_game tgg_match_from_game tgg_fighter_at tgg_fighter_port tgg_fighter_follower
        tgg_fighter_gobj tgg_fighter_of tgg_content_character_count tgg_content_character_id tgg_content_character_number
        tgg_content_costume tgg_content_costume_pick tgg_content_stage_count tgg_content_stage_id tgg_content_stage_number tgg_content_stage_name
        tgg_content_hash tgg_net_open_ tgg_net_close tgg_net_local_port tgg_net_send
        tgg_net_recv tgg_net_wait tgg_net_resolve tgg_net_addr_format tgg_net_addr_equal
        tgg_net_interfaces tgg_net_host_name tgg_net_time_ms tgg_net_error tgg_net_connect_
        tgg_net_connected tgg_net_write tgg_net_read tgg_net_random tgg_net_trust_roots
        tgg_account_ticket tgg_account_poll tgg_account_cancel
        tgg_companion_add_cap tgg_companion_set_online tgg_companion_set_replay
        tgg_companion_emit_event tgg_companion_on_command)

# The example mods build against the SDK as their own projects would, with
# the toolchain this build uses.
set(TGG_EXAMPLE_BUILD_OPTIONS)
if(CMAKE_TOOLCHAIN_FILE)
    list(APPEND TGG_EXAMPLE_BUILD_OPTIONS "-DCMAKE_TOOLCHAIN_FILE=${CMAKE_TOOLCHAIN_FILE}")
endif()
foreach(example damage-log lcancel-trainer landing-lag-x2 multi-file template)
add_test(NAME example-${example}
    COMMAND ${CMAKE_CTEST_COMMAND} --build-and-test
        "${CMAKE_CURRENT_SOURCE_DIR}/mods/examples/${example}"
        "${CMAKE_BINARY_DIR}/examples/${example}"
        --build-generator "${CMAKE_GENERATOR}"
        --build-options "-DTGG_SDK=${CMAKE_BINARY_DIR}/tgg-melee-sdk"
            "-DTGG_MODS_DIR=${CMAKE_BINARY_DIR}/examples/mods"
            ${TGG_EXAMPLE_BUILD_OPTIONS})
endforeach()

install(TARGETS tgg-melee RUNTIME DESTINATION bin)
install(FILES ${TGG_DATA_FILES} DESTINATION bin)

# The SDK's matrix and vector routines compute the console's bits (gc-mtx)
add_executable(sdk-mtx-test host/tests/sdk_mtx.c)
target_include_directories(sdk-mtx-test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/host/sdk/include")
target_link_libraries(sdk-mtx-test PRIVATE tgg_convert tgg_gpu_sdl ${TGG_SDL3_TARGET} m)
if(WIN32)
    target_link_options(sdk-mtx-test PRIVATE -static-libgcc -static-libstdc++)
    target_link_libraries(sdk-mtx-test PRIVATE -Wl,-Bstatic winpthread -Wl,-Bdynamic)
    tgg_copy_runtime_dlls(sdk-mtx-test)
endif()
add_test(NAME sdk-mtx COMMAND sdk-mtx-test)

# GCI memory-card folder implementation (gc-card)
add_executable(sdk-card-test host/tests/sdk_card.c)
target_compile_definitions(sdk-card-test PRIVATE TARGET_PC)
target_include_directories(sdk-card-test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/host"
    "${CMAKE_CURRENT_SOURCE_DIR}/host/sdk/include")
target_link_libraries(sdk-card-test PRIVATE tgg_convert tgg_gpu_sdl ${TGG_SDL3_TARGET} m)
if(WIN32)
    target_link_options(sdk-card-test PRIVATE -static-libgcc -static-libstdc++)
    target_link_libraries(sdk-card-test PRIVATE -Wl,-Bstatic winpthread -Wl,-Bdynamic)
    tgg_copy_runtime_dlls(sdk-card-test)
endif()
add_test(NAME sdk-card COMMAND sdk-card-test)

add_test(NAME registry-check COMMAND tgg-melee --registry-check)

# tgg/net.h on this system's sockets (host/net bundled in libtgg_gfx.a)
add_executable(net-test host/tests/net.c)
target_include_directories(net-test PRIVATE host mods/include mods/src)
target_link_libraries(net-test PRIVATE tgg_convert)
if(WIN32)
    target_link_options(net-test PRIVATE -static-libgcc -static-libstdc++)
    target_link_libraries(net-test PRIVATE -Wl,-Bstatic winpthread -Wl,-Bdynamic)
endif()
add_test(NAME net COMMAND net-test)

# The mod API's structs keep the sizes mods built for 1.0 lay them out with
add_executable(sizes-test host/tests/sizes.c)
target_include_directories(sizes-test PRIVATE mods/include)
add_test(NAME sizes COMMAND sizes-test)

# Full GX frontend + SDL3 GPU ubershader conformance test (no game assets).
# Exercises lighting, TEV, textures, Z-tex, indirect, display lists, GXCopyTex,
# D3D12 sampler-heap command-buffer splitting, and native-res ui2d.
add_executable(tgg-gfx-conformance host/gfx/conformance_main.c)
target_compile_definitions(tgg-gfx-conformance PRIVATE TARGET_PC)
target_include_directories(tgg-gfx-conformance PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/host/sdk/include")
target_link_libraries(tgg-gfx-conformance PRIVATE
    tgg_convert
    tgg_gpu_sdl
    ${TGG_SDL3_TARGET}
    m)
if(WIN32)
    target_link_options(tgg-gfx-conformance PRIVATE -static-libgcc -static-libstdc++)
    target_link_libraries(tgg-gfx-conformance PRIVATE -Wl,-Bstatic winpthread -Wl,-Bdynamic)
    tgg_copy_runtime_dlls(tgg-gfx-conformance)
endif()
add_test(NAME gfx-conformance COMMAND tgg-gfx-conformance)
if(NOT CMAKE_CROSSCOMPILING)
    add_test(NAME gfx-rust-tests
        COMMAND ${CARGO} test --locked
            --manifest-path "${CMAKE_CURRENT_SOURCE_DIR}/host/Cargo.toml"
            -p tgg-gfx -p tgg-support -p tgg-convert -p tgg-net
            --target-dir "${TGG_CONVERT_TARGET_DIR}")
endif()

# Rollback CoW page tracker (host/track.c + platform write-fault backend)
if(WIN32)
    set(TGG_TEST_PLATFORM host/platform_win32.c)
else()
    set(TGG_TEST_PLATFORM host/platform_posix.c)
endif()
add_executable(track-test host/tests/track.c host/track.c ${TGG_TEST_PLATFORM})
target_include_directories(track-test PRIVATE host mods/include mods/src)
if(WIN32)
    target_link_libraries(track-test PRIVATE -Wl,-Bstatic winpthread -Wl,-Bdynamic)
endif()
add_test(NAME track COMMAND track-test)

# Content saves, clean disc cache bounds, and path helpers
add_executable(saves-clean-test host/tests/saves_clean.c host/saves.c host/clean.c host/paths.c ${TGG_TEST_PLATFORM})
target_include_directories(saves-clean-test PRIVATE host mods/include mods/src)
target_link_libraries(saves-clean-test PRIVATE melee_game_headers tgg_convert tgg_gpu_sdl ${TGG_SDL3_TARGET} m)
if(WIN32)
    target_link_options(saves-clean-test PRIVATE -static-libgcc -static-libstdc++)
    target_link_libraries(saves-clean-test PRIVATE -Wl,-Bstatic winpthread -Wl,-Bdynamic)
    tgg_copy_runtime_dlls(saves-clean-test)
endif()
add_test(NAME saves-clean COMMAND saves-clean-test)

# Slippi .slp reader/writer C99 ABI (melee-replay)
add_executable(replay-abi-test host/tests/replay_abi.c)
target_link_libraries(replay-abi-test PRIVATE tgg_convert tgg_gpu_sdl ${TGG_SDL3_TARGET} m)
if(WIN32)
    target_link_options(replay-abi-test PRIVATE -static-libgcc -static-libstdc++)
    target_link_libraries(replay-abi-test PRIVATE -Wl,-Bstatic winpthread -Wl,-Bdynamic)
    tgg_copy_runtime_dlls(replay-abi-test)
endif()
add_test(NAME replay-abi COMMAND replay-abi-test)

# MEP-3 melee-handoff C99 ABI & host/support JSON helpers
add_executable(handoff-abi-test host/tests/handoff_abi.c)
target_include_directories(handoff-abi-test PRIVATE host)
target_link_libraries(handoff-abi-test PRIVATE tgg_convert tgg_gpu_sdl ${TGG_SDL3_TARGET} m)
if(WIN32)
    target_link_options(handoff-abi-test PRIVATE -static-libgcc -static-libstdc++)
    target_link_libraries(handoff-abi-test PRIVATE -Wl,-Bstatic winpthread -Wl,-Bdynamic)
    tgg_copy_runtime_dlls(handoff-abi-test)
endif()
add_test(NAME handoff-abi COMMAND handoff-abi-test)

# Mod API 1.2 target-minor gating (TGG_API_TARGET_MINOR=1 vs 2)
add_executable(api-minor-test host/tests/api_minor_1.c host/tests/api_minor_2.c)
target_include_directories(api-minor-test PRIVATE mods/include)
add_test(NAME api-minor COMMAND api-minor-test)

# Mod API 1.2 end-to-end C + Luau MEP-2 status & MEP-3 handoff test
add_library(tgg_companion_test_obj OBJECT host/companion.c)
target_compile_definitions(tgg_companion_test_obj PRIVATE TARGET_PC)
target_include_directories(tgg_companion_test_obj PRIVATE host mods/include mods/src)
target_link_libraries(tgg_companion_test_obj PRIVATE melee_game_headers tgg_convert ${TGG_SDL3_TARGET})
add_executable(mod-mep-test host/tests/mod_mep.cpp host/script_mep.cpp)
target_include_directories(mod-mep-test PRIVATE host mods/include mods/src)
target_link_libraries(mod-mep-test PRIVATE tgg_companion_test_obj tgg_script tgg_convert tgg_gpu_sdl ${TGG_SDL3_TARGET} m)
if(WIN32)
    target_link_options(mod-mep-test PRIVATE -static-libgcc -static-libstdc++)
    target_link_libraries(mod-mep-test PRIVATE -Wl,-Bstatic winpthread -Wl,-Bdynamic)
    tgg_copy_runtime_dlls(mod-mep-test)
endif()
add_test(NAME mod-mep COMMAND mod-mep-test)
