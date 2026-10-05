# Writes a game's mod SDK; tgg_mod_game runs it on every build with
# -D inputs=<file> naming what it resolved for the game target. Every file is
# rewritten only when its contents change, so a build that changes no game
# header rebuilds nothing.
#
# The SDK is a folder that can move anywhere, its paths relative to it:
#   tgg-game-sdk.json     what a mod is compiled with (docs/package-format.md)
#   TggMod.cmake          tgg_use_sdk and tgg_add_mod, for CMake projects
#   symbols.txt           the game's symbols (written by tgg-symbols)
#   include/tgg/          the mod API, and layout.h with the layout id
#   include/game/<n>/     every header of the game's n-th include directory
#
# The layout id is the first 16 hex digits of a SHA-256 over every header the
# SDK ships, which is every header on the game's include path but the port's
# own private directories (by its path in the SDK and its contents), the
# game's definitions and options, the compiler family, the target processor,
# the pointer size and the target triple. Any change to a game header gives a
# new id, and mods are rebuilt for it.
include("${inputs}")

function(write_if_changed path content)
    if(EXISTS "${path}")
        file(READ "${path}" old)
        if(old STREQUAL content)
            return()
        endif()
    endif()
    file(WRITE "${path}" "${content}")
endfunction()

function(json_list out)
    set(items)
    foreach(value IN LISTS ARGN)
        string(REPLACE "\\" "\\\\" value "${value}")
        string(REPLACE "\"" "\\\"" value "${value}")
        list(APPEND items "\"${value}\"")
    endforeach()
    list(JOIN items ", " items)
    set(${out} "[${items}]" PARENT_SCOPE)
endfunction()

# Options must not name files, or the SDK would depend on where it was
# written.
set(options)
foreach(opt IN LISTS opts)
    if(opt MATCHES "/" OR opt MATCHES "^-I" OR opt MATCHES "^-include")
        message(FATAL_ERROR "SDK: the game option '${opt}' names a file")
    elseif(NOT opt STREQUAL "")
        list(APPEND options "${opt}")
    endif()
endforeach()

# The game's headers, copied; copies of headers the game no longer has go.
set(layout "")
set(include_dirs)
set(kept)
set(n 0)
foreach(dir IN LISTS includes)
    # The mod API has its own place in the SDK, below.
    cmake_path(COMPARE "${dir}" EQUAL "${mods_include}" is_api)
    if(is_api)
        continue()
    endif()
    # Headers only the port's own code includes are no part of what mods see.
    set(is_private FALSE)
    foreach(private IN LISTS private_includes)
        cmake_path(COMPARE "${dir}" EQUAL "${private}" same)
        if(same)
            set(is_private TRUE)
        endif()
    endforeach()
    if(is_private)
        continue()
    endif()
    file(GLOB_RECURSE headers RELATIVE "${dir}" "${dir}/*.h")
    list(SORT headers)
    foreach(header IN LISTS headers)
        set(copy "${sdk}/include/game/${n}/${header}")
        get_filename_component(sub "${copy}" DIRECTORY)
        file(MAKE_DIRECTORY "${sub}")
        file(COPY_FILE "${dir}/${header}" "${copy}" ONLY_IF_DIFFERENT)
        file(SHA256 "${copy}" digest)
        string(APPEND layout "${n}/${header} ${digest}\n")
        list(APPEND kept "${copy}")
    endforeach()
    list(APPEND include_dirs "include/game/${n}")
    math(EXPR n "${n} + 1")
endforeach()
file(GLOB_RECURSE present "${sdk}/include/game/*")
list(REMOVE_ITEM present ${kept})
if(present)
    file(REMOVE ${present})
endif()
list(APPEND include_dirs include)

string(APPEND layout "defs ${defs}\nopts ${options}\n"
    "${compiler} ${processor} ${pointer}\ntarget ${target}\n")
string(SHA256 abi "${layout}")
string(SUBSTRING "${abi}" 0 16 abi)

file(READ "${mods_include}/tgg/mod.h" mod_h)
string(REGEX MATCH "#define TGG_API_MAJOR ([0-9]+)" _ "${mod_h}")
set(api_major "${CMAKE_MATCH_1}")
string(REGEX MATCH "#define TGG_API_MINOR ([0-9]+)" _ "${mod_h}")
set(api_version "${api_major}.${CMAKE_MATCH_1}")

file(MAKE_DIRECTORY "${sdk}/include/tgg")
foreach(header mod.h events.h)
    file(COPY_FILE "${mods_include}/tgg/${header}" "${sdk}/include/tgg/${header}"
        ONLY_IF_DIFFERENT)
endforeach()
file(COPY_FILE "${mod_cmake}" "${sdk}/TggMod.cmake" ONLY_IF_DIFFERENT)
write_if_changed("${sdk}/include/tgg/layout.h"
"/* Written by the ${name} build: the game layout and target mods are built for. */
#ifndef TGG_LAYOUT_H
#define TGG_LAYOUT_H
#define TGG_GAME_ABI \"${abi}\"
#define TGG_GAME_TARGET \"${target}\"
#endif
")

json_list(include_dirs ${include_dirs})
json_list(definitions ${defs})
json_list(options ${options})
write_if_changed("${sdk}/tgg-game-sdk.json"
"{
  \"api\": \"tgg-melee/${api_major}\",
  \"api_version\": \"${api_version}\",
  \"name\": \"${name}\",
  \"game_abi\": \"${abi}\",
  \"compiler\": \"${compiler}\",
  \"processor\": \"${processor}\",
  \"target\": \"${target}\",
  \"include_dirs\": ${include_dirs},
  \"definitions\": ${definitions},
  \"options\": ${options},
  \"symbols\": \"symbols.txt\"
}
")

write_if_changed("${bin}/game_info.c"
"/* Written by the ${name} build: what the mod loader checks mods against. */
const char tgg_game_abi[] = \"${abi}\";
const char tgg_game_target[] = \"${target}\";

/* Read from the executable by installers: the manifest API, the layout id,
 * the game's name and the target, each NUL-terminated. */
__attribute__((used, retain, section(\"tgg_port\"))) static const char tgg_port_info[] =
    \"tgg-melee/${api_major}\\0${abi}\\0${name}\\0${target}\";
")
