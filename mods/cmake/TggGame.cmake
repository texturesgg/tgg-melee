# Making a game hookable and writing its SDK.
#
# tgg_mod_game(<game library> <executable> NAME <name> [VERSION <version>]
#              [SOURCE <dir>] [DOCS <dir>]
#              [PRIVATE_INCLUDES <dirs>...] [EXPORTS <functions>...])
#   Compiles the game library so mods can hook it, links the mod runtime
#   into the executable with a table of the game's globals for mods, and writes the SDK
#   mods build against to <build dir>/<name>-sdk/ on every build. Mods built
#   in the same directory (tgg_add_mod) use the game's headers in place.
#   VERSION is the game's own version (default "dev"), which the SDK and the
#   executable's tgg_port section carry.
#   SOURCE is the game's source directory, one of its include directories:
#   the SDK carries it whole, code included, for mod makers to read.
#   DOCS is a folder of Markdown pages for mod makers: the SDK carries it as
#   docs/, with the links that leave it pointed at the SDK's own folders.
#   PRIVATE_INCLUDES are
#   include directories only the port's own code uses: the SDK doesn't ship
#   their headers and the layout id doesn't cover them.
#   EXPORTS are functions of the executable's own code (outside the game
#   library) that mods may call, beside the runtime's: symbols.txt lists them as
#   "runtime", and mods reach them through the same table as the game's globals.
#
# The flags: every game function gets an entry pad for the runtime to patch
# (five bytes of NOPs on x86-64, one NOP on AArch64). -fPIC keeps exported functions from being inlined into their
# callers, since GCC treats them as interposable, and the -fno-* flags keep
# GCC from making private copies of statics or inlining small functions and
# functions called once, so hooks see the calls. GCC's early inliner still
# inlines trivial functions; symbols.txt marks the functions it did that to.
# MinGW has no interposition (-fPIC does nothing there, every global binds to
# its own definition), so the same effect takes the flags that turn off the
# rest of what inlines a function that isn't declared inline. On macOS the
# game and its built-in modules are assembled through tools/macos-as.sh,
# which drops the table of pads GCC writes there and keeps float-to-unsigned
# conversions as they are on x86-64.

include("${CMAKE_CURRENT_LIST_DIR}/TggMod.cmake")

function(tgg_mod_game game exe)
    cmake_parse_arguments(PARSE_ARGV 2 arg "" "NAME;VERSION;SOURCE;DOCS;CONSOLE"
        "PRIVATE_INCLUDES;EXPORTS")
    tgg_processor(processor)
    if(processor STREQUAL "aarch64")
        set(pad_flag -fpatchable-function-entry=1,0)
    else()
        set(pad_flag -fpatchable-function-entry=5,0)
    endif()
    set(hook_flags
        ${pad_flag}
        -fno-ipa-sra
        -fno-ipa-cp-clone
        -fno-partial-inlining
        -fno-inline-functions-called-once
        -fno-inline-small-functions)
    if(WIN32)
        list(APPEND hook_flags -fno-inline-functions -fno-early-inlining)
    else()
        list(APPEND hook_flags -fPIC)
    endif()
    if(NOT arg_NAME)
        message(FATAL_ERROR "tgg_mod_game(${game} ${exe}): NAME is required")
    endif()
    if(NOT arg_VERSION)
        set(arg_VERSION dev)
    endif()
    set(here "${CMAKE_CURRENT_FUNCTION_LIST_DIR}")
    cmake_path(SET mods_include NORMALIZE "${here}/../include")
    set(sdk "${CMAKE_CURRENT_BINARY_DIR}/${arg_NAME}-sdk")
    set(bin "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/${arg_NAME}-mods")

    target_compile_options(${game} PRIVATE ${hook_flags})
    set(as_flag)
    set(macos_as)
    set(macos_toolchain)
    if(APPLE AND CMAKE_C_COMPILER_ID STREQUAL "GNU")
        set(macos_as "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../tools/macos-as.sh")
        cmake_path(SET macos_toolchain NORMALIZE
            "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../../cmake/toolchains/macos.cmake")
        # GCC assembles the game through tools/macos-as.sh, which it runs as
        # "as" from this folder
        set(as_dir "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/tgg-gcc-as")
        configure_file("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../tools/macos-as.sh" "${as_dir}/as"
            COPYONLY FILE_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE
            GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
        set(as_flag "-B${as_dir}/")
        # Not part of the game's options, which the SDK carries
        set_property(TARGET ${game} APPEND PROPERTY COMPILE_OPTIONS "${as_flag}")
    endif()
    # The game emits events (tgg/internal/emit.h).
    target_include_directories(${game} PRIVATE "${mods_include}")
    set_target_properties(${game} PROPERTIES C_STANDARD 17 C_EXTENSIONS ON)

    tgg_target_triple(target)
    # The game's include path, definitions and options as the compiler sees
    # them, usage requirements included, without the hook flags.
    set(includes "$<TARGET_PROPERTY:${game},INCLUDE_DIRECTORIES>")
    set(defs "$<TARGET_PROPERTY:${game},COMPILE_DEFINITIONS>")
    set(hook_regex "^((${hook_flags})|-B.*)$")
    string(REPLACE ";" "|" hook_regex "${hook_regex}")
    string(REPLACE "," "$<COMMA>" hook_regex "${hook_regex}")
    set(opts "-std=gnu17;$<FILTER:$<TARGET_PROPERTY:${game},COMPILE_OPTIONS>,EXCLUDE,${hook_regex}>")
    # The oldest glibc release builds run on (TGG_PORTABLE), and so the newest
    # symbol version a mod may ask glibc for.
    set(glibc 2.34)
    set(TGG_SDK_LIBRARIES_VALUE m)
    if(WIN32)
        set(glibc "")
        set(TGG_SDK_LIBRARIES_VALUE "")
    elseif(APPLE)
        set(glibc "")
    endif()
    # tgg-layout hashes the headers the layout id and the API lock are made
    # of (tools/tgg_layout.c); like tgg-symbols it runs on the machine that
    # builds.
    set(layout_sources "${here}/../tools/tgg_layout.c" "${here}/../src/sha256.c")
    if(CMAKE_CROSSCOMPILING)
        set(layout_tool "${CMAKE_BINARY_DIR}/tgg-layout-host")
        if(NOT TARGET tgg-layout)
            find_program(TGG_HOST_CC NAMES gcc cc REQUIRED)
            add_custom_command(OUTPUT "${layout_tool}"
                COMMAND "${TGG_HOST_CC}" -O1 -I "${here}/../src" -I "${mods_include}"
                    -o "${layout_tool}" ${layout_sources}
                DEPENDS ${layout_sources}
                COMMENT "Building tgg-layout for this machine"
                VERBATIM)
            add_custom_target(tgg-layout DEPENDS "${layout_tool}")
        endif()
    else()
        if(NOT TARGET tgg-layout)
            add_executable(tgg-layout ${layout_sources})
            target_include_directories(tgg-layout PRIVATE "${here}/../src" "${mods_include}")
        endif()
        set(layout_tool "$<TARGET_FILE:tgg-layout>")
    endif()
    # tgg-script, which checks and packs script mods (mods/tools/tgg-script.cpp)
    set(script_tool "")
    if(TARGET tgg-script)
        set(script_tool "$<TARGET_FILE:tgg-script>")
    endif()
    file(GENERATE OUTPUT "${bin}/sdk-inputs.cmake" CONTENT
"set(sdk [==[${sdk}]==])
set(layout_tool [==[${layout_tool}]==])
set(api_lock [==[${here}/../api.lock]==])
set(bin [==[${bin}]==])
set(name [==[${arg_NAME}]==])
set(version [==[${arg_VERSION}]==])
set(source [==[${arg_SOURCE}]==])
set(docs [==[${arg_DOCS}]==])
set(glibc [==[${glibc}]==])
set(libraries [==[${TGG_SDK_LIBRARIES_VALUE}]==])
set(mods_include [==[${mods_include}]==])
set(private_includes [==[${arg_PRIVATE_INCLUDES}]==])
set(mod_cmake [==[${here}/TggMod.cmake]==])
set(check_cmake [==[${here}/TggCheck.cmake]==])
set(imports_cmake [==[${here}/TggImports.cmake]==])
set(kindcheck_cmake [==[${here}/TggKindCheck.cmake]==])
set(fnaddr_source [==[${here}/../tools/tgg_fnaddr.c]==])
set(script_tool [==[${script_tool}]==])
set(mods_root [==[${here}/..]==])
set(macos_as [==[${macos_as}]==])
set(macos_toolchain [==[${macos_toolchain}]==])
set(compiler [==[${CMAKE_C_COMPILER_ID}]==])
set(compiler_version [==[${CMAKE_C_COMPILER_VERSION}]==])
set(examples [==[${here}/../examples]==])
set(processor [==[${processor}]==])
set(pointer [==[${CMAKE_SIZEOF_VOID_P}]==])
set(target [==[${target}]==])
set(includes [==[${includes}]==])
set(defs [==[${defs}]==])
set(opts [==[${opts}]==])
")
    # Cheap enough (well under a second) to run on every build; it rewrites
    # only what changed, so nothing rebuilds unless the layout did.
    add_custom_target(${arg_NAME}-sdk ALL
        COMMAND ${CMAKE_COMMAND} -D "inputs=${bin}/sdk-inputs.cmake" -P "${here}/TggSdk.cmake"
        BYPRODUCTS "${bin}/game_info.c" "${sdk}/include/tgg/target.h" "${sdk}/include/tgg/game/layout.h"
            "${sdk}/tgg-game-sdk.json"
        COMMENT "Writing the ${arg_NAME} SDK"
        VERBATIM)
    if(TARGET tgg-script)
        add_dependencies(${arg_NAME}-sdk tgg-script)
    endif()

    # symbols.txt for the SDK, game_imports.h (how mods reach the game's
    # globals) and hookinfo.c, which the executable links: the table of the
    # game's globals the loader hands mods, less what libc and libm define,
    # so mods keep calling the C library's own powf and __assert.
    file(MAKE_DIRECTORY "${sdk}/include/tgg")
    file(GENERATE OUTPUT "${bin}/header-dirs.txt" CONTENT "$<JOIN:${includes},\n>\n")
    # tgg-symbols runs on the machine that builds, whatever the game is built
    # for: a cross build compiles it with the host's compiler.
    if(CMAKE_CROSSCOMPILING)
        set(symbols_tool "${CMAKE_BINARY_DIR}/tgg-symbols-host")
        if(NOT TARGET tgg-symbols)
            find_program(TGG_HOST_CC NAMES gcc cc REQUIRED)
            add_custom_command(OUTPUT "${symbols_tool}"
                COMMAND "${TGG_HOST_CC}" -O1 -o "${symbols_tool}"
                    "${here}/../tools/tgg_symbols.c" -ldw -lelf
                DEPENDS "${here}/../tools/tgg_symbols.c"
                COMMENT "Building tgg-symbols for this machine"
                VERBATIM)
            add_custom_target(tgg-symbols DEPENDS "${symbols_tool}")
        endif()
    else()
        if(NOT TARGET tgg-symbols AND APPLE)
            # Mach-O objects, read without elfutils (tools/tgg_dwarf.h)
            add_executable(tgg-symbols "${here}/../tools/tgg_symbols.c")
        elseif(NOT TARGET tgg-symbols)
            add_executable(tgg-symbols "${here}/../tools/tgg_symbols.c")
            # elfutils, for the game's DWARF
            find_library(TGG_DW_LIBRARY dw REQUIRED)
            find_library(TGG_ELF_LIBRARY elf REQUIRED)
            find_path(TGG_DW_INCLUDE elfutils/libdw.h REQUIRED)
            target_include_directories(tgg-symbols PRIVATE "${TGG_DW_INCLUDE}")
            target_link_libraries(tgg-symbols PRIVATE "${TGG_DW_LIBRARY}" "${TGG_ELF_LIBRARY}")
        endif()
        set(symbols_tool tgg-symbols)
    endif()
    # tgg-statics fills the executable's table of statics once it is linked
    # (tools/tgg_statics.c); like tgg-symbols it runs on the machine that builds.
    if(CMAKE_CROSSCOMPILING)
        set(statics_tool "${CMAKE_BINARY_DIR}/tgg-statics-host")
        if(NOT TARGET tgg-statics)
            find_program(TGG_HOST_CC NAMES gcc cc REQUIRED)
            add_custom_command(OUTPUT "${statics_tool}"
                COMMAND "${TGG_HOST_CC}" -O1 -o "${statics_tool}"
                    "${here}/../tools/tgg_statics.c"
                DEPENDS "${here}/../tools/tgg_statics.c"
                COMMENT "Building tgg-statics for this machine"
                VERBATIM)
            add_custom_target(tgg-statics DEPENDS "${statics_tool}")
        endif()
    else()
        if(NOT TARGET tgg-statics)
            add_executable(tgg-statics "${here}/../tools/tgg_statics.c")
        endif()
        set(statics_tool tgg-statics)
    endif()
    if(WIN32)
        set(abi win64)
        set(libraries libmsvcrt.a libmingwex.a libmingw32.a)
    elseif(APPLE)
        set(abi sysv)
        if(processor STREQUAL "aarch64")
            set(abi aapcs64)
        endif()
        # The C library's text stubs in the SDK
        set(libraries)
    else()
        set(abi sysv)
        set(libraries libc.so.6 libm.so.6)
    endif()
    set(exports)
    foreach(name IN LISTS arg_EXPORTS)
        list(APPEND exports --export ${name})
    endforeach()
    set(exclude)
    set(prefix)
    if(APPLE)
        set(prefix --prefix _)
        foreach(lib libsystem_c libsystem_m)
            list(APPEND exclude --exclude "${CMAKE_OSX_SYSROOT}/usr/lib/system/${lib}.tbd")
        endforeach()
    endif()
    foreach(lib ${libraries})
        execute_process(COMMAND "${CMAKE_C_COMPILER}" -print-file-name=${lib}
            OUTPUT_VARIABLE path OUTPUT_STRIP_TRAILING_WHITESPACE)
        if(IS_ABSOLUTE "${path}")
            list(APPEND exclude --exclude "${path}")
        endif()
    endforeach()
    # The console game's symbols and splits (CONSOLE: the decomp's config/GALE01):
    # each symbol's 1.02 address, its identity across decomp renames
    set(console)
    set(console_files)
    if(arg_CONSOLE)
        set(console --console "${arg_CONSOLE}")
        set(console_files "${arg_CONSOLE}/symbols.txt" "${arg_CONSOLE}/splits.txt")
    endif()
    add_custom_command(
        OUTPUT "${sdk}/symbols.txt" "${sdk}/include/tgg/game_imports.h" "${sdk}/include/tgg/imports.h"
               "${bin}/hookinfo.c" "${bin}/statics.c" "${sdk}/include/tgg/game/aliases.h"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${sdk}/include/tgg/game"
        COMMAND ${symbols_tool} "$<TARGET_FILE:${game}>"
            --symbols "${sdk}/symbols.txt" --imports "${sdk}/include/tgg/game_imports.h"
            --stable-imports "${sdk}/include/tgg/imports.h"
            --headers "${bin}/header-dirs.txt" --hookinfo "${bin}/hookinfo.c"
            --statics "${bin}/statics.c" --abi ${abi} ${prefix}
            ${console}
            --aliases "${here}/../aliases.txt" --aliases-header "${sdk}/include/tgg/game/aliases.h"
            ${exclude} --export tgg_log_ --export tgg_resim --export tgg_original_
            --export tgg_in_match --export tgg_mod_loaded --export tgg_mod_export ${exports}
        DEPENDS ${game} tgg-symbols "${bin}/header-dirs.txt" ${console_files} "${here}/../aliases.txt"
        COMMENT "Listing the ${arg_NAME} symbols"
        VERBATIM)
    add_custom_target(${arg_NAME}-symbols ALL
        DEPENDS "${sdk}/symbols.txt" "${sdk}/include/tgg/game_imports.h" "${bin}/hookinfo.c"
                "${bin}/statics.c")
    # The SDK is whole once its symbols are written: mods built here check
    # their libraries against them.
    add_dependencies(${arg_NAME}-sdk ${arg_NAME}-symbols tgg-layout)

    target_sources(${exe} PRIVATE "${bin}/game_info.c" "${bin}/hookinfo.c"
        "${bin}/statics.c")
    target_link_libraries(${exe} PRIVATE tgg_mods)
    if(APPLE)
        # Apple's linker folds functions whose code is the same into one body
        # (the constant-propagated copies of a hundred files' empty callbacks),
        # which a hook on one would then take for all, and which leaves the
        # folded names out of the debug map tgg-statics reads.
        target_link_options(${exe} PRIVATE -Wl,-no_deduplicate)
    endif()
    # The executable's table of statics (statics.c) gets its addresses after
    # each link, from the symbol table the link leaves in the file. The loader
    # reads the table, so a release can strip the symbol table.
    add_dependencies(${exe} ${arg_NAME}-sdk ${arg_NAME}-symbols tgg-statics)
    set(resign)
    if(APPLE)
        # Filling the table changes the signed executable: sign it again (ad hoc)
        set(resign COMMAND codesign -f -s - "$<TARGET_FILE:${exe}>")
    endif()
    add_custom_command(TARGET ${exe} POST_BUILD
        COMMAND ${statics_tool} "$<TARGET_FILE:${exe}>"
        ${resign}
        COMMENT "Filling the ${arg_NAME} table of statics"
        VERBATIM)

    # Mods built here (tgg_add_mod) use the game's headers in place. A
    # stable-tier mod gets the API's folders alone.
    set(TGG_SDK_STABLE_INCLUDES "${mods_include};${sdk}/include" PARENT_SCOPE)
    if(glibc)
        set(TGG_SDK_STABLE_FORCE_INCLUDES "${sdk}/include/tgg/imports.h;${mods_include}/tgg/internal/glibc.h" PARENT_SCOPE)
    else()
        set(TGG_SDK_STABLE_FORCE_INCLUDES "${sdk}/include/tgg/imports.h" PARENT_SCOPE)
    endif()
    set(TGG_SDK_INCLUDES "${includes};${sdk}/include" PARENT_SCOPE)
    set(TGG_SDK_DEFINITIONS "${defs}" PARENT_SCOPE)
    set(TGG_SDK_OPTIONS "${opts}" PARENT_SCOPE)
    if(glibc)
        set(TGG_SDK_FORCE_INCLUDES "${sdk}/include/tgg/game_imports.h;${mods_include}/tgg/internal/glibc.h;${mods_include}/tgg/game/tier.h" PARENT_SCOPE)
    else()
        set(TGG_SDK_FORCE_INCLUDES "${sdk}/include/tgg/game_imports.h;${mods_include}/tgg/game/tier.h" PARENT_SCOPE)
    endif()
    if(WIN32)
        set(TGG_SDK_LIBRARIES "" PARENT_SCOPE)
    elseif(APPLE)
        set(TGG_SDK_LIBRARIES m PARENT_SCOPE)
    else()
        set(TGG_SDK_LIBRARIES m PARENT_SCOPE)
    endif()

    set(TGG_SDK_GLIBC ${glibc} PARENT_SCOPE)
    set(TGG_SDK_SYMBOLS "${sdk}/symbols.txt" PARENT_SCOPE)
    set(TGG_SDK_TARGET ${arg_NAME}-sdk PARENT_SCOPE)
    message(STATUS "${arg_NAME}: mod SDK in ${sdk}")
endfunction()
