# Writes a game's mod SDK; tgg_mod_game runs it on every build with
# -D inputs=<file> naming what it resolved for the game target. Every file is
# rewritten only when its contents change, so a build that changes no game
# header rebuilds nothing.
#
# The SDK is a folder that can move anywhere, its paths relative to it:
#   tgg-game-sdk.json     what a mod is compiled with (docs/package-format.md)
#   TggMod.cmake          tgg_use_sdk and tgg_add_mod, for CMake projects
#   sim-writes.txt        what changes the simulation (mods/api/gen.py), for a mod's build
#   luau/tgg.luau         the script API's types (mods/api/gen.py), for editors
#   TggCheck.cmake        the check tgg_add_mod runs on each mod it builds
#   TggKindCheck.cmake    the warning where a mod compares a fighter's own kind
#   tools/tgg_fnaddr.c    the check for game function addresses, built for the host
#   tools/tgg-script      checks script mods and lists what they change
#   tools/macos-as.sh     on macOS, the assembler filter mods are built through
#   toolchain.cmake       on macOS, the CMake toolchain file mods are built with
#   examples/             the example mods, the template among them
#   docs/                 the mod-maker docs, when the game has them
#   symbols.txt           the game's symbols (written by tgg-symbols)
#   include/tgg/          the mod API, target.h with the target, docs.h with the
#                         docs URL, imports.h and glibc.h, which every stable-tier
#                         mod source is compiled with
#   include/tgg/game/     the game tier's API, layout.h with the layout id, and
#                         aliases.h; game_imports.h beside it in include/tgg/
#   compile_flags.txt     the flags, for clangd and other editors reading the SDK
#   game/                 the game's source directory, whole: headers and code
#   include/game/<n>/     every header of the game's other include directories
#
# The layout id is the first 16 hex digits of a SHA-256 over every header the
# SDK ships, which is every header on the game's include path but the port's
# own private directories (by its directory's place on the include path, its
# path within it and its code: tgg-layout leaves comments and whitespace out),
# the game's definitions and options, the compiler family, the target
# processor, the pointer size and the target triple. A change to a game
# header's code or to how the game is compiled gives a new id, and game-tier
# mods are rebuilt for it; a comment doesn't. Stable-tier mods carry no layout
# id, only the API version and the target. The API's own headers (tgg/ and
# tgg/game/) and the mod build scripts count by the API version, which
# mods/api.lock keeps honest (below), so the API version isn't part of the id.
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
            list(APPEND layout_labels "${n}/${file}")
            list(APPEND layout_files "${copy}")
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
# and folders left empty, deepest first
file(GLOB_RECURSE dirs LIST_DIRECTORIES true "${sdk}/examples/*")
list(SORT dirs ORDER DESCENDING)
foreach(dir IN LISTS dirs)
    if(IS_DIRECTORY "${dir}")
        file(GLOB left "${dir}/*" "${dir}/.*")
        if(NOT left)
            file(REMOVE_RECURSE "${dir}")
        endif()
    endif()
endforeach()
list(APPEND include_dirs include)

# hash_files(<out> <files...>): each file's hash from tgg-layout, as code for a
# .h or .c (comments and whitespace don't count) and byte for byte otherwise,
# in the files' order.
function(hash_files out)
    string(JOIN "\n" list ${ARGN})
    file(WRITE "${bin}/layout-files.txt" "${list}\n")
    execute_process(COMMAND "${layout_tool}" "${bin}/layout-files.txt"
        OUTPUT_VARIABLE lines RESULT_VARIABLE failed)
    if(failed)
        message(FATAL_ERROR "SDK: tgg-layout failed")
    endif()
    string(REGEX REPLACE " [^\n]*" "" lines "${lines}")
    string(STRIP "${lines}" lines)
    string(REPLACE "\n" ";" lines "${lines}")
    set(${out} "${lines}" PARENT_SCOPE)
endfunction()

hash_files(digests ${layout_files})
foreach(label digest IN ZIP_LISTS layout_labels digests)
    string(APPEND layout "${label} ${digest}\n")
endforeach()

file(READ "${mods_include}/tgg/version.h" mod_h)
string(REGEX MATCH "#define TGG_API_MAJOR ([0-9]+)" _ "${mod_h}")
set(api_major "${CMAKE_MATCH_1}")
string(REGEX MATCH "#define TGG_API_MINOR ([0-9]+)" _ "${mod_h}")
set(api_version "${api_major}.${CMAKE_MATCH_1}")

string(APPEND layout "defs ${defs}\nopts ${options}\n"
    "${compiler} ${processor} ${pointer}\ntarget ${target}\n")
# The mod API counts by its version: a mod declares the API version it was
# built with, and the loader takes it while the major is the game's and the
# minor isn't newer. What the API is (its headers, and how mods are built and
# linked against the game) is pinned in mods/api.lock for that version, so a
# change to it can't go by unnoticed: the build stops until the change is
# either a new API version (TGG_API_MINOR for additions, TGG_API_MAJOR for
# anything a built mod would trip on) or written into the lock as one built
# mods still fit (TGG_API_RELOCK=1 for one build).
file(GLOB api_headers "${mods_include}/tgg/*.h")
file(GLOB api_game_headers "${mods_include}/tgg/game/*.h")
file(GLOB api_gen_headers "${mods_include}/tgg/gen/*.h")
list(SORT api_headers)
list(SORT api_game_headers)
list(SORT api_gen_headers)
list(APPEND api_headers ${api_game_headers} ${api_gen_headers})
set(api_files ${api_headers} "${mod_cmake}" "${check_cmake}" "${imports_cmake}" "${kindcheck_cmake}" "${fnaddr_source}")
set(api_labels)
foreach(file IN LISTS api_files)
    get_filename_component(api_name "${file}" NAME)
    if(file IN_LIST api_game_headers)
        set(api_name "tgg/game/${api_name}")
    elseif(file IN_LIST api_gen_headers)
        set(api_name "tgg/gen/${api_name}")
    elseif(file IN_LIST api_headers)
        set(api_name "tgg/${api_name}")
    endif()
    list(APPEND api_labels "${api_name}")
endforeach()
hash_files(api_digests ${api_files})
set(lock "version ${api_version}\n")
foreach(label digest IN ZIP_LISTS api_labels api_digests)
    string(APPEND lock "${digest} ${label}\n")
endforeach()
set(locked "")
if(EXISTS "${api_lock}")
    file(STRINGS "${api_lock}" lock_lines REGEX "^[^#]")
    foreach(line IN LISTS lock_lines)
        string(APPEND locked "${line}\n")
    endforeach()
endif()
if(NOT locked STREQUAL lock)
    if("$ENV{TGG_API_RELOCK}" STREQUAL "1")
        file(WRITE "${api_lock}"
            "# The mod API as tgg-melee's mods are built against it: its version, and a hash\n"
            "# of each header and mod build script (comments and whitespace in C don't count).\n"
            "# Written by a build with TGG_API_RELOCK=1; see mods/cmake/TggSdk.cmake.\n"
            "${lock}")
        message(STATUS "SDK: wrote ${api_lock} for API ${api_version}")
    else()
        set(changed)
        foreach(label digest IN ZIP_LISTS api_labels api_digests)
            if(NOT locked MATCHES "(^|\n)${digest} ")
                list(APPEND changed "${label}")
            endif()
        endforeach()
        if(NOT locked MATCHES "(^|\n)version ${api_version}\n")
            list(PREPEND changed "the version (${api_version})")
        endif()
        list(JOIN changed ", " changed)
        message(FATAL_ERROR
            "The mod API changed since mods/api.lock: ${changed}.\n"
            "Mods built before this change load into this game while the API version stays "
            "the same, so decide:\n"
            "- An addition (a new function, event or header): raise TGG_API_MINOR in "
            "mods/include/tgg/version.h.\n"
            "- A change a built mod would trip on (a type, a record, a signature, how mods "
            "link): raise TGG_API_MAJOR.\n"
            "- Neither (docs, a check, a message): the version stays.\n"
            "Then build once with TGG_API_RELOCK=1 to write the lock, and commit it.")
    endif()
endif()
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

file(MAKE_DIRECTORY "${sdk}/include/tgg/game" "${sdk}/include/tgg/internal")
set(headers mod.h version.h events.h control.h rollback.h internal/import.h internal/companion.h draw.h input.h screen.h menu.h settings.h
    files.h net.h restart.h session.h account.h snapshot.h content.h fighter.h match.h status.h handoff.h
    game/tier.h game/hooks.h game/bridge.h game/events.h game/fighters.h game/stages.h)
if(glibc)
    list(APPEND headers internal/glibc.h)
endif()
foreach(header IN LISTS headers)
    copy_with_docs("${mods_include}/tgg/${header}" "${sdk}/include/tgg/${header}")
endforeach()
# The curated layer's headers, as mods/api/gen.py wrote them
file(MAKE_DIRECTORY "${sdk}/include/tgg/gen")
file(STRINGS "${mods_root}/api/headers.txt" curated_headers)
foreach(header IN LISTS curated_headers)
    copy_with_docs("${mods_include}/${header}" "${sdk}/include/${header}")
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
file(COPY_FILE "${mods_root}/api/sim-writes.txt" "${sdk}/sim-writes.txt" ONLY_IF_DIFFERENT)
file(MAKE_DIRECTORY "${sdk}/luau")
file(COPY_FILE "${mods_root}/api/tgg.luau" "${sdk}/luau/tgg.luau" ONLY_IF_DIFFERENT)
file(COPY_FILE "${kindcheck_cmake}" "${sdk}/TggKindCheck.cmake" ONLY_IF_DIFFERENT)
file(MAKE_DIRECTORY "${sdk}/tools")
copy_with_docs("${fnaddr_source}" "${sdk}/tools/tgg_fnaddr.c")
if(script_tool)
    get_filename_component(script_tool_name "${script_tool}" NAME)
    file(COPY_FILE "${script_tool}" "${sdk}/tools/${script_tool_name}" ONLY_IF_DIFFERENT)
endif()
# Each decomp sync's rename map (mods/renames/), which `tgg mod fix` reads
file(GLOB renames "${mods_root}/renames/*.json")
file(REMOVE_RECURSE "${sdk}/renames")
if(renames)
    file(MAKE_DIRECTORY "${sdk}/renames")
    foreach(map IN LISTS renames)
        get_filename_component(map_name "${map}" NAME)
        file(COPY_FILE "${map}" "${sdk}/renames/${map_name}" ONLY_IF_DIFFERENT)
    endforeach()
endif()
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
# mods/include/tgg and game/src are examples/, include/tgg and game/ here, one folder up from docs/ as in the repository.
# Only what there is: copies of removed pages go.
set(kept_docs)
if(docs)
    file(GLOB_RECURSE doc_files RELATIVE "${docs}" "${docs}/*.md")
    foreach(file IN LISTS doc_files)
        file(READ "${docs}/${file}" text)
        # The words that name those places in the repository
        string(REPLACE "its `game/` folder (in this repository it's [`game/src`](../../game/src))"
            "its [`game/`](../../game) folder" text "${text}")
        string(REPLACE "[`mods/include/tgg`]" "[`include/tgg`]" text "${text}")
        string(REPLACE "](../../mods/examples" "](../../examples" text "${text}")
        string(REPLACE "](../../mods/include/tgg" "](../../include/tgg" text "${text}")
        string(REPLACE "](../../mods/api/tgg.luau" "](../../luau/tgg.luau" text "${text}")
        string(REPLACE "](../../game/src" "](../../game" text "${text}")
        string(REPLACE "](../mods/examples" "](../examples" text "${text}")
        string(REPLACE "](../mods/include/tgg" "](../include/tgg" text "${text}")
        string(REPLACE "](../game/src" "](../game" text "${text}")
        get_filename_component(sub "${sdk}/docs/${file}" DIRECTORY)
        file(MAKE_DIRECTORY "${sub}")
        write_if_changed("${sdk}/docs/${file}" "${text}")
        list(APPEND kept_docs "${sdk}/docs/${file}")
    endforeach()
    if(EXISTS "${docs}/images")
        file(GLOB_RECURSE doc_images RELATIVE "${docs}" "${docs}/images/*")
        foreach(file IN LISTS doc_images)
            get_filename_component(sub "${sdk}/docs/${file}" DIRECTORY)
            file(MAKE_DIRECTORY "${sub}")
            file(COPY_FILE "${docs}/${file}" "${sdk}/docs/${file}" ONLY_IF_DIFFERENT)
            list(APPEND kept_docs "${sdk}/docs/${file}")
        endforeach()
    endif()
    # The reading order textures.gg shows (scripts/docs-index.py). Every page it names must exist
    if(EXISTS "${docs}/nav.json")
        file(READ "${docs}/nav.json" nav_json)
        string(JSON section_count LENGTH "${nav_json}" nav)
        math(EXPR last "${section_count} - 1")
        foreach(i RANGE ${last})
            string(JSON page_count LENGTH "${nav_json}" nav ${i} pages)
            math(EXPR last_page "${page_count} - 1")
            foreach(j RANGE ${last_page})
                string(JSON page GET "${nav_json}" nav ${i} pages ${j})
                if(NOT EXISTS "${docs}/${page}.md")
                    message(FATAL_ERROR "${docs}/nav.json names \"${page}\", which isn't a page there")
                endif()
            endforeach()
        endforeach()
        write_if_changed("${sdk}/docs/nav.json" "${nav_json}")
        list(APPEND kept_docs "${sdk}/docs/nav.json")
    endif()
endif()
file(GLOB_RECURSE present "${sdk}/docs/*")
list(REMOVE_ITEM present ${kept_docs})
if(present)
    file(REMOVE ${present})
endif()

file(REMOVE "${sdk}/include/tgg/layout.h")
write_if_changed("${sdk}/include/tgg/target.h"
"/* Written by the ${name} build: the target every mod is built for. */
#ifndef TGG_TARGET_H
#define TGG_TARGET_H
#define TGG_TARGET \"${target}\"
#endif
")
write_if_changed("${sdk}/include/tgg/game/layout.h"
"/* Written by the ${name} build: the game layout game-tier mods are built for. */
#ifndef TGG_GAME_LAYOUT_H
#define TGG_GAME_LAYOUT_H
#define TGG_GAME_LAYOUT \"${abi}\"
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
# A game-tier mod carries the layout record (tgg/game/tier.h) whatever it
# includes, so one that names only the game's own headers still can't load on
# another layout.
set(force_includes "include/tgg/game_imports.h")
if(glibc)
    list(APPEND force_includes "include/tgg/internal/glibc.h")
endif()
list(APPEND force_includes "include/tgg/game/tier.h")
# A stable-tier mod gets none of the game: only the API's include folder, the
# runtime's functions (imports.h), and the options, which say how its code is
# compiled (floating point), not how the game's structs are laid out.
set(stable_force_includes "include/tgg/imports.h")
if(glibc)
    list(APPEND stable_force_includes "include/tgg/internal/glibc.h")
endif()
json_list(force_includes ${force_includes})
json_list(stable_force_includes ${stable_force_includes})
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
  \"stable\": {
    \"include_dirs\": [\"include\"],
    \"definitions\": [],
    \"options\": ${options},
    \"force_includes\": ${stable_force_includes}
  },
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
