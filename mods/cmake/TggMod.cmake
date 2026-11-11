# Building tgg-melee mods. The port's SDK carries a copy of this file:
#
#   set(TGG_SDK "" CACHE PATH "tgg-melee's mod SDK")
#   include("${TGG_SDK}/TggMod.cmake")
#   tgg_use_sdk("${TGG_SDK}")
#   tgg_add_mod(my-mod)
#
# tgg_use_sdk(<dir>)
#   Loads the SDK in <dir>: the include path, definitions and options every
#   mod is compiled with, so its view of each game struct matches the game's.
#
# tgg_add_mod(<name> [SOURCES <files>...] [MANIFEST <manifest.json>])
#   Builds a mod into ${TGG_MODS_DIR}/<id>/, ready to copy into the game's
#   mods folder: mod.so (mod.dll on Windows), the manifest, and the mod's files/, assets/ and
#   include/ folders when it has them. The defaults follow a mod repository's
#   layout: every src/**/*.c, sorted, and manifest.json. The sources are
#   compiled to objects, TggImports.cmake writes the import object that gives
#   the game functions and variables they use their addresses (tgg/import.h),
#   and both are linked. After each build it checks the library
#   (TggCheck.cmake): a mod using something the game doesn't have, or needing
#   a newer glibc than the game runs on, fails to build.
#
# TGG_MOD_DEBUG=ON builds mods with -O0 -g instead of -O2, for gdb.

set(TGG_MODS_DIR "${CMAKE_BINARY_DIR}/mods" CACHE PATH "Where mod packages are built")
option(TGG_MOD_DEBUG "Build mods with -O0 -g, for debugging" OFF)
# compile_commands.json in the build folder, for clangd (the template's .clangd
# points it there).
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# The C compiler's target triple, without the vendor field when it says
# nothing (unknown, pc): x86_64-linux-gnu. MinGW's x86_64-w64-mingw32 is
# x86_64-windows-gnu, as the other toolchains for it name it.
function(tgg_target_triple out)
    if(CMAKE_C_COMPILER_TARGET)
        set(triple "${CMAKE_C_COMPILER_TARGET}")
    else()
        execute_process(COMMAND "${CMAKE_C_COMPILER}" -dumpmachine
            OUTPUT_VARIABLE triple OUTPUT_STRIP_TRAILING_WHITESPACE RESULT_VARIABLE failed)
        if(failed OR NOT triple)
            message(FATAL_ERROR "${CMAKE_C_COMPILER} -dumpmachine failed")
        endif()
    endif()
    if(triple MATCHES "^([^-]+)-(w64|pc)-mingw32$")
        set(triple "${CMAKE_MATCH_1}-windows-gnu")
    endif()
    # macOS: without the Darwin version GCC was built on (aarch64-apple-darwin24)
    if(triple MATCHES "^(.*-apple-darwin)[0-9.]*$")
        set(triple "${CMAKE_MATCH_1}")
    endif()
    # Nix's GCC says arm64-apple-darwin, Homebrew's aarch64-apple-darwin
    if(triple MATCHES "^arm64-apple-darwin$")
        set(triple "aarch64-apple-darwin")
    endif()
    string(REPLACE "-" ";" parts "${triple}")
    list(LENGTH parts n)
    if(n GREATER_EQUAL 3)
        list(GET parts 1 vendor)
        if(vendor STREQUAL "unknown" OR vendor STREQUAL "pc")
            list(REMOVE_AT parts 1)
        endif()
    endif()
    list(JOIN parts "-" triple)
    set(${out} "${triple}" PARENT_SCOPE)
endfunction()

# The processor under the name every platform gives it: Windows says AMD64,
# macOS arm64.
function(tgg_processor out)
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(AMD64|amd64|x86_64)$")
        set(${out} x86_64 PARENT_SCOPE)
    elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(arm64|ARM64|aarch64)$")
        set(${out} aarch64 PARENT_SCOPE)
    else()
        set(${out} "${CMAKE_SYSTEM_PROCESSOR}" PARENT_SCOPE)
    endif()
endfunction()

function(tgg_use_sdk dir)
    set(file "${dir}/tgg-game-sdk.json")
    if(NOT EXISTS "${file}")
        message(FATAL_ERROR "tgg_use_sdk: no SDK in '${dir}' "
            "(see https://textures.gg/docs/mods/latest/getting-started#your-first-mod)")
    endif()
    file(READ "${file}" json)
    foreach(field api name compiler processor target)
        string(JSON ${field} GET "${json}" ${field})
    endforeach()
    if(NOT api STREQUAL "tgg-melee/0")
        message(FATAL_ERROR "tgg_use_sdk: '${dir}' is a ${api} SDK; this file is for tgg-melee/0")
    endif()
    tgg_target_triple(ours)
    tgg_processor(ours_processor)
    if(NOT CMAKE_C_COMPILER_ID STREQUAL compiler
       OR NOT ours_processor STREQUAL processor OR NOT ours STREQUAL target)
        message(FATAL_ERROR "tgg_use_sdk: ${name} was built with ${compiler} for "
            "${target}; this project uses ${CMAKE_C_COMPILER_ID} for ${ours} "
            "(see https://textures.gg/docs/mods/latest/writing-mods#building)")
    endif()
    # The SDK's options (-ftrivial-auto-var-init) need GCC 12. The layout
    # doesn't depend on the GCC version: the x86-64 ABI fixes it.
    if(CMAKE_C_COMPILER_VERSION VERSION_LESS 12)
        message(FATAL_ERROR "tgg_use_sdk: mods build with GCC 12 or later; this is GCC "
            "${CMAKE_C_COMPILER_VERSION} "
            "(see https://textures.gg/docs/mods/latest/getting-started#what-you-need)")
    endif()
    foreach(field include_dirs definitions options force_includes libraries)
        set(${field})
        string(JSON n LENGTH "${json}" ${field})
        if(n GREATER 0)
            math(EXPR last "${n} - 1")
            foreach(i RANGE ${last})
                string(JSON value GET "${json}" ${field} ${i})
                list(APPEND ${field} "${value}")
            endforeach()
        endif()
    endforeach()
    list(TRANSFORM include_dirs PREPEND "${dir}/")
    list(TRANSFORM force_includes PREPEND "${dir}/")
    string(JSON glibc GET "${json}" glibc)
    string(JSON symbols GET "${json}" symbols)
    set(TGG_SDK_INCLUDES "${include_dirs}" PARENT_SCOPE)
    set(TGG_SDK_DEFINITIONS "${definitions}" PARENT_SCOPE)
    set(TGG_SDK_OPTIONS "${options}" PARENT_SCOPE)
    set(TGG_SDK_FORCE_INCLUDES "${force_includes}" PARENT_SCOPE)
    set(TGG_SDK_LIBRARIES "${libraries}" PARENT_SCOPE)
    set(TGG_SDK_GLIBC "${glibc}" PARENT_SCOPE)
    set(TGG_SDK_SYMBOLS "${dir}/${symbols}" PARENT_SCOPE)
    set(TGG_SDK_TARGET "" PARENT_SCOPE)
endfunction()

# The checker for a mod's use of game function addresses (tools/tgg_fnaddr.c),
# built once per project for the machine that builds: a cross build compiles
# it with the host's compiler. The SDK has the source in tools/, the
# repository beside cmake/.
function(tgg_fnaddr_tool out)
    set(here "${CMAKE_CURRENT_FUNCTION_LIST_DIR}")
    if(EXISTS "${here}/tools/tgg_fnaddr.c")
        set(source "${here}/tools/tgg_fnaddr.c")
    else()
        set(source "${here}/../tools/tgg_fnaddr.c")
    endif()
    set(tool "${CMAKE_BINARY_DIR}/tgg-fnaddr-host${CMAKE_HOST_EXECUTABLE_SUFFIX}")
    if(NOT TARGET tgg-fnaddr)
        find_program(TGG_HOST_CC NAMES cc gcc clang REQUIRED NO_CMAKE_FIND_ROOT_PATH)
        add_custom_command(OUTPUT "${tool}"
            COMMAND "${TGG_HOST_CC}" -O1 -o "${tool}" "${source}"
            DEPENDS "${source}"
            COMMENT "Building tgg-fnaddr for this machine"
            VERBATIM)
        add_custom_target(tgg-fnaddr DEPENDS "${tool}")
    endif()
    set(${out} "${tool}" PARENT_SCOPE)
endfunction()

function(tgg_add_mod name)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "MANIFEST" "SOURCES")
    if(NOT DEFINED TGG_SDK_INCLUDES)
        message(FATAL_ERROR "tgg_add_mod(${name}): load an SDK first (tgg_use_sdk)")
    endif()
    if(NOT arg_SOURCES)
        file(GLOB_RECURSE arg_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.c")
        list(SORT arg_SOURCES)
    endif()
    if(NOT arg_SOURCES)
        message(FATAL_ERROR "tgg_add_mod(${name}): no sources, and no src/**/*.c")
    endif()
    if(NOT arg_MANIFEST)
        set(arg_MANIFEST manifest.json)
    endif()
    get_filename_component(manifest "${arg_MANIFEST}" ABSOLUTE)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${manifest}")
    file(READ "${manifest}" json)
    string(JSON id ERROR_VARIABLE no_id GET "${json}" id)
    if(no_id)
        message(FATAL_ERROR "tgg_add_mod(${name}): ${manifest} has no id")
    endif()
    get_filename_component(source "${manifest}" DIRECTORY)
    set(out "${TGG_MODS_DIR}/${id}")

    # The sources compile to objects first: what they use of the game is read
    # from them (TggImports.cmake) into an import object that is linked in
    # with them (tgg/import.h).
    set(target tgg-mod-${name})
    set(objects ${target}-objects)
    set(imports "${CMAKE_CURRENT_BINARY_DIR}/${target}-imports.c")
    add_library(${objects} OBJECT ${arg_SOURCES})
    # The same pass warns where a mod takes a game function's address
    # (tools/tgg_fnaddr.c), since comparing it with the game's pointer fails.
    tgg_fnaddr_tool(fnaddr)
    # And where it compares a fighter's own kind with a vanilla fighter's
    # (TggKindCheck.cmake), which is false for a fighter a mod adds.
    set(kind_sources)
    foreach(source IN LISTS arg_SOURCES)
        get_filename_component(source "${source}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
        list(APPEND kind_sources "${source}")
    endforeach()
    list(JOIN kind_sources "|" kind_sources)
    add_custom_command(OUTPUT "${imports}"
        COMMAND ${CMAKE_COMMAND} -D "nm=${CMAKE_NM}" -D "objects=$<JOIN:$<TARGET_OBJECTS:${objects}>,|>"
            -D "out=${imports}" -P "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/TggImports.cmake"
        COMMAND "${fnaddr}" $<TARGET_OBJECTS:${objects}>
        COMMAND ${CMAKE_COMMAND} -D "sources=${kind_sources}" -P "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/TggKindCheck.cmake"
        DEPENDS $<TARGET_OBJECTS:${objects}> "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/TggImports.cmake"
            tgg-fnaddr "${fnaddr}"
        COMMAND_EXPAND_LISTS
        VERBATIM)
    add_library(${target} MODULE $<TARGET_OBJECTS:${objects}> "${imports}")
    set_target_properties(${target} PROPERTIES
        PREFIX ""
        OUTPUT_NAME mod
        C_VISIBILITY_PRESET hidden
        LIBRARY_OUTPUT_DIRECTORY "${out}")
    set_target_properties(${objects} PROPERTIES
        POSITION_INDEPENDENT_CODE ON
        C_VISIBILITY_PRESET hidden)
    # -O2 whatever the build type, as the registry builds mods, unless this
    # is a build for debugging.
    if(TGG_MOD_DEBUG)
        set(opt -O0 -g)
    else()
        set(opt -O2)
    endif()
    string(MAKE_C_IDENTIFIER "${id}" self)
    foreach(compiled ${objects} ${target})
        # SYSTEM: GCC warns about the game's own headers (scalar storage
        # order), and a mod's build should show only the mod's warnings.
        target_include_directories(${compiled} SYSTEM PRIVATE ${TGG_SDK_INCLUDES})
        # A provider's own include/ (the API header it ships), as its users see it:
        # the one beside its manifest, wherever the CMake project is
        if(IS_DIRECTORY "${source}/include")
            target_include_directories(${compiled} PRIVATE "${source}/include")
        endif()
        # A provider's own TGG_API declarations become exports (tgg/mod.h).
        target_compile_definitions(${compiled} PRIVATE ${TGG_SDK_DEFINITIONS} TGG_SELF_${self}=1)
        target_compile_options(${compiled} PRIVATE ${TGG_SDK_OPTIONS} ${opt})
        foreach(file IN LISTS TGG_SDK_FORCE_INCLUDES)
            target_compile_options(${compiled} PRIVATE "SHELL:-include \"${file}\"")
        endforeach()
        if(TGG_SDK_TARGET)
            add_dependencies(${compiled} ${TGG_SDK_TARGET})
        endif()
    endforeach()
    target_link_libraries(${target} PRIVATE ${TGG_SDK_LIBRARIES})
    # On macOS, GCC assembles mods through the filter the game is assembled
    # through (tools/macos-as.sh), so a float converted to an unsigned type
    # wraps as it does in the game and on x86-64.
    if(APPLE AND CMAKE_C_COMPILER_ID STREQUAL "GNU")
        set(as_source "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/tools/macos-as.sh")
        if(NOT EXISTS "${as_source}")
            set(as_source "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../tools/macos-as.sh")
        endif()
        set(as_dir "${CMAKE_BINARY_DIR}/CMakeFiles/tgg-gcc-as")
        configure_file("${as_source}" "${as_dir}/as" COPYONLY
            FILE_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE
            GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
        target_compile_options(${objects} PRIVATE "-B${as_dir}/")
    endif()

    # The copy runs after a link, so a manifest edit has to relink the mod.
    set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS "${manifest}")
    # A DLL links against nothing it can't find: a name the game doesn't
    # have fails the link, and there are no symbol versions to check.
    if(APPLE)
        # A bundle links against nothing it can't find either; what is left to
        # check is that it takes nothing but the C library from outside.
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -D "library=$<TARGET_FILE:${target}>" -D "nm=${CMAKE_NM}"
                -D "symbols=${TGG_SDK_SYMBOLS}" -D "glibc=" -D macos=ON
                -P "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/TggCheck.cmake"
            VERBATIM)
    elseif(NOT CMAKE_SYSTEM_NAME STREQUAL "Windows")
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -D "library=$<TARGET_FILE:${target}>" -D "nm=${CMAKE_NM}"
                -D "symbols=${TGG_SDK_SYMBOLS}" -D "glibc=${TGG_SDK_GLIBC}"
                -P "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/TggCheck.cmake"
            VERBATIM)
    endif()
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${manifest}" "${out}/manifest.json"
        VERBATIM)
    foreach(folder files assets include)
        if(IS_DIRECTORY "${source}/${folder}")
            add_custom_command(TARGET ${target} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E rm -rf "${out}/${folder}"
                COMMAND ${CMAKE_COMMAND} -E copy_directory "${source}/${folder}" "${out}/${folder}"
                VERBATIM)
        endif()
    endforeach()
endfunction()
