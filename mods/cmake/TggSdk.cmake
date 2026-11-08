# Writes a game's mod SDK; tgg_mod_game runs it on every build with
# -D inputs=<file> naming what it resolved for the game target. Every file is
# rewritten only when its contents change, so a build that changes no game
# header rebuilds nothing.
#
# The SDK is a folder that can move anywhere, its paths relative to it:
#   tgg-game-sdk.json     what a mod is compiled with (docs/package-format.md)
#   TggMod.cmake          tgg_use_sdk and tgg_add_mod, for CMake projects
#   TggCheck.cmake        the check tgg_add_mod runs on each mod it builds
#   tools/tgg_fnaddr.c    the check for game function addresses, built for the host
#   tools/macos-as.sh     on macOS, the assembler filter mods are built through
#   toolchain.cmake       on macOS, the CMake toolchain file mods are built with
#   examples/             the example mods, the template among them
#   docs/                 the mod-maker docs, when the game has them
#   builtin/              the sources of the game's built-in modules
#   symbols.txt           the game's symbols (written by tgg-symbols)
#   include/tgg/          the mod API, layout.h with the layout id, docs.h with the
#                         docs URL, and glibc.h, which every mod source is compiled with
#   compile_flags.txt     the flags, for clangd and other editors reading the SDK
#   game/                 the game's source directory, whole: headers and code
#   include/game/<n>/     every header of the game's other include directories
#
# The layout id is the first 16 hex digits of a SHA-256 over every header the
# SDK ships, which is every header on the game's include path but the port's
# own private directories (by its directory's place on the include path, its
# path within it and its contents), the game's definitions and options, the
# compiler family, the target processor, the pointer size and the target
# triple, and the mod API headers and mod build scripts. Any change to a
# game header or to how mods are built gives a new id, and mods are rebuilt
# for it.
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

# Copies a text file the SDK ships, with this release's docs version in the links that say
# "latest".
function(copy_with_docs from to)
    file(READ "${from}" text)
    string(REPLACE "textures.gg/docs/mods/latest/" "textures.gg/docs/mods/${docs_version}/" text "${text}")
    write_if_changed("${to}" "${text}")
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

# The game's headers, copied; copies of files the game no longer has go.
# The game's source directory is copied whole, .c files too, to game/: the
# game's code to read, under the names this build has. Only its headers count
# toward the layout id.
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
    cmake_path(COMPARE "${dir}" EQUAL "${source}" is_source)
    if(is_source)
        set(place "game")
        file(GLOB_RECURSE files RELATIVE "${dir}" "${dir}/*")
    else()
        set(place "include/game/${n}")
        file(GLOB_RECURSE files RELATIVE "${dir}" "${dir}/*.h")
    endif()
    list(SORT files)
    foreach(file IN LISTS files)
        set(copy "${sdk}/${place}/${file}")
        get_filename_component(sub "${copy}" DIRECTORY)
        file(MAKE_DIRECTORY "${sub}")
        file(COPY_FILE "${dir}/${file}" "${copy}" ONLY_IF_DIFFERENT)
        list(APPEND kept "${copy}")
        if(file MATCHES "\\.h$")
            file(SHA256 "${copy}" digest)
            string(APPEND layout "${n}/${file} ${digest}\n")
        endif()
    endforeach()
    list(APPEND include_dirs "${place}")
    math(EXPR n "${n} + 1")
endforeach()
file(GLOB_RECURSE present "${sdk}/include/game/*" "${sdk}/game/*")
list(REMOVE_ITEM present ${kept})
if(present)
    file(REMOVE ${present})
endif()
list(APPEND include_dirs include)

string(APPEND layout "defs ${defs}\nopts ${options}\n"
    "${compiler} ${processor} ${pointer}\ntarget ${target}\n")
# The mod API and how mods are built and linked against the game: a mod built
# with another version of these doesn't fit this game, even when the game's
# own headers are the same. Hashed as written, before the docs links get their
# version.
file(GLOB api_headers "${mods_include}/tgg/*.h")
list(SORT api_headers)
foreach(file IN LISTS api_headers ITEMS "${mod_cmake}" "${check_cmake}" "${imports_cmake}"
        "${fnaddr_source}")
    file(SHA256 "${file}" digest)
    get_filename_component(api_file "${file}" NAME)
    string(APPEND layout "api/${api_file} ${digest}\n")
endforeach()
string(SHA256 abi "${layout}")
string(SUBSTRING "${abi}" 0 16 abi)

# The docs these headers and the port's messages link to: https://textures.gg/docs/mods/<version>/<page>,
# the release's major.minor. A build without a release version (dev, or anything that
# isn't X.Y...) links to "latest". The headers in the repository say "latest"; the SDK's
# copies get the version.
if(version MATCHES "^([0-9]+)\\.([0-9]+)")
    set(docs_version "${CMAKE_MATCH_1}.${CMAKE_MATCH_2}")
else()
    set(docs_version "latest")
endif()
set(docs_url "https://textures.gg/docs/mods/${docs_version}")

file(READ "${mods_include}/tgg/mod.h" mod_h)
string(REGEX MATCH "#define TGG_API_MAJOR ([0-9]+)" _ "${mod_h}")
set(api_major "${CMAKE_MATCH_1}")
string(REGEX MATCH "#define TGG_API_MINOR ([0-9]+)" _ "${mod_h}")
set(api_version "${api_major}.${CMAKE_MATCH_1}")

file(MAKE_DIRECTORY "${sdk}/include/tgg")
set(headers mod.h events.h control.h rollback.h import.h draw.h input.h screen.h settings.h
    files.h net.h restart.h)
if(glibc)
    list(APPEND headers glibc.h)
endif()
foreach(header IN LISTS headers)
    copy_with_docs("${mods_include}/tgg/${header}" "${sdk}/include/tgg/${header}")
endforeach()
write_if_changed("${sdk}/include/tgg/docs.h"
"/* Written by the ${name} build: where the mod docs for this release are. */
#ifndef TGG_DOCS_H
#define TGG_DOCS_H
/* ${docs_url}/<page>#<anchor> is a docs page of this release. */
#define TGG_DOCS_URL \"${docs_url}\"
#endif
")
copy_with_docs("${mod_cmake}" "${sdk}/TggMod.cmake")
copy_with_docs("${check_cmake}" "${sdk}/TggCheck.cmake")
file(COPY_FILE "${imports_cmake}" "${sdk}/TggImports.cmake" ONLY_IF_DIFFERENT)
file(MAKE_DIRECTORY "${sdk}/tools")
copy_with_docs("${fnaddr_source}" "${sdk}/tools/tgg_fnaddr.c")
if(macos_as)
    file(COPY_FILE "${macos_as}" "${sdk}/tools/macos-as.sh" ONLY_IF_DIFFERENT)
endif()
if(macos_toolchain)
    file(COPY_FILE "${macos_toolchain}" "${sdk}/toolchain.cmake" ONLY_IF_DIFFERENT)
endif()

# The example mods, the template among them, to start from without the
# repository. Only what the examples have: copies of removed files go.
file(GLOB_RECURSE example_files RELATIVE "${examples}" "${examples}/*")
set(kept_examples)
foreach(file IN LISTS example_files)
    get_filename_component(sub "${sdk}/examples/${file}" DIRECTORY)
    file(MAKE_DIRECTORY "${sub}")
    file(COPY_FILE "${examples}/${file}" "${sdk}/examples/${file}" ONLY_IF_DIFFERENT)
    list(APPEND kept_examples "${sdk}/examples/${file}")
endforeach()
file(GLOB_RECURSE present "${sdk}/examples/*")
list(REMOVE_ITEM present ${kept_examples})
if(present)
    file(REMOVE ${present})
endif()
# The docs, to read without the repository. Links that leave the docs folder
# go to where the SDK keeps the same thing: the repository's mods/examples,
# mods/include/tgg, game/src and mods/builtin are examples/, include/tgg,
# game/ and builtin/ here, one folder up from docs/ as in the repository.
# Only what there is: copies of removed pages go.
set(kept_docs)
if(docs)
    file(GLOB doc_files RELATIVE "${docs}" "${docs}/*.md")
    foreach(file IN LISTS doc_files)
        file(READ "${docs}/${file}" text)
        # The words that name those places in the repository
        string(REPLACE "its `game/` folder (in this repository it's [`game/src`](../game/src))"
            "its [`game/`](../game/src) folder" text "${text}")
        string(REPLACE "[`mods/builtin/`]" "[`builtin/`]" text "${text}")
        string(REPLACE "[`mods/include/tgg`]" "[`include/tgg`]" text "${text}")
        string(REPLACE "](../mods/examples" "](../examples" text "${text}")
        string(REPLACE "](../mods/include/tgg" "](../include/tgg" text "${text}")
        string(REPLACE "](../mods/builtin" "](../builtin" text "${text}")
        string(REPLACE "](../game/src" "](../game" text "${text}")
        file(MAKE_DIRECTORY "${sdk}/docs")
        write_if_changed("${sdk}/docs/${file}" "${text}")
        list(APPEND kept_docs "${sdk}/docs/${file}")
    endforeach()
endif()
file(GLOB present "${sdk}/docs/*")
list(REMOVE_ITEM present ${kept_docs})
if(present)
    file(REMOVE ${present})
endif()

# The built-in modules' sources: worked examples of the API.
set(kept_builtin)
foreach(file IN LISTS builtin)
    get_filename_component(leaf "${file}" NAME)
    file(MAKE_DIRECTORY "${sdk}/builtin")
    file(COPY_FILE "${file}" "${sdk}/builtin/${leaf}" ONLY_IF_DIFFERENT)
    list(APPEND kept_builtin "${sdk}/builtin/${leaf}")
endforeach()
file(GLOB present "${sdk}/builtin/*")
list(REMOVE_ITEM present ${kept_builtin})
if(present)
    file(REMOVE ${present})
endif()

write_if_changed("${sdk}/include/tgg/layout.h"
"/* Written by the ${name} build: the game layout and target mods are built for. */
#ifndef TGG_LAYOUT_H
#define TGG_LAYOUT_H
#define TGG_GAME_ABI \"${abi}\"
#define TGG_GAME_TARGET \"${target}\"
#endif
")

# clangd reads compile_flags.txt for every file below it, with relative paths
# from its folder, so the game's code in game/ can be browsed with
# go-to-definition wherever the SDK is. clang doesn't know GCC's
# scalar_storage_order attribute.
set(flags "-xc")
foreach(opt IN LISTS options)
    string(APPEND flags "\n${opt}")
endforeach()
foreach(def IN LISTS defs)
    string(APPEND flags "\n-D${def}")
endforeach()
foreach(dir IN LISTS include_dirs)
    string(APPEND flags "\n-I${dir}")
endforeach()
write_if_changed("${sdk}/compile_flags.txt" "${flags}\n-Wno-unknown-attributes\n")

json_list(include_dirs ${include_dirs})
json_list(definitions ${defs})
json_list(options ${options})
set(force_includes "include/tgg/game_imports.h")
if(glibc)
    list(APPEND force_includes "include/tgg/glibc.h")
endif()
json_list(force_includes ${force_includes})
json_list(libraries ${libraries})
write_if_changed("${sdk}/tgg-game-sdk.json"
"{
  \"api\": \"tgg-melee/${api_major}\",
  \"api_version\": \"${api_version}\",
  \"name\": \"${name}\",
  \"version\": \"${version}\",
  \"game_abi\": \"${abi}\",
  \"compiler\": \"${compiler}\",
  \"compiler_version\": \"${compiler_version}\",
  \"processor\": \"${processor}\",
  \"target\": \"${target}\",
  \"include_dirs\": ${include_dirs},
  \"definitions\": ${definitions},
  \"options\": ${options},
  \"force_includes\": ${force_includes},
  \"libraries\": ${libraries},
  \"glibc\": \"${glibc}\",
  \"symbols\": \"symbols.txt\"
}
")

write_if_changed("${bin}/game_info.c"
"/* Written by the ${name} build: what the mod loader checks mods against. */
const char tgg_game_abi[] = \"${abi}\";
const char tgg_game_target[] = \"${target}\";
const char tgg_game_version[] = \"${version}\";
const char tgg_game_api_version[] = \"${api_version}\";
const char tgg_game_docs_url[] = \"${docs_url}\";

/* Read from the executable by installers: the manifest API, the layout id,
 * the game's name, the target and the game's version, each NUL-terminated.
 * Each NUL ends its own literal: \"\\0\" followed by a digit would read as an
 * octal escape. */
#ifdef __APPLE__
#define TGG_PORT_SECTION_ used, section(\"__TEXT,tgg_port\")
#else
#define TGG_PORT_SECTION_ used, retain, section(\"tgg_port\")
#endif
__attribute__((TGG_PORT_SECTION_)) static const char tgg_port_info[] =
    \"tgg-melee/${api_major}\\0\" \"${abi}\\0\" \"${name}\\0\" \"${target}\\0\" \"${version}\";
")
