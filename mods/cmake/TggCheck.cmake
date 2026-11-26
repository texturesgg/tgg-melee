# Checks a mod's library for what the game would refuse at load, so the build
# fails instead of the game; tgg_add_mod runs it after each build:
#
#   cmake -D library=<mod.so> -D nm=<nm> -D symbols=<symbols.txt>
#         -D glibc=<oldest glibc> -P TggCheck.cmake
#
# - The library takes nothing from the game by name: every game function and
#   variable a mod uses goes through its import object (tgg/internal/import.h), which
#   the loader fills. A symbol left undefined that isn't the C library's is a
#   name the mod used without the SDK's headers, or one of the GameCube SDK
#   functions the game calls (OSReport, VIGetRetraceCount), which are the
#   port's own and not the mod's to call.
# - No glibc symbol version may be newer than the oldest glibc the game runs
#   on, or the mod would load where it was built and be refused on older
#   systems.
# On macOS (-D macos=ON) every name left undefined must come from libSystem,
# the C library; there are no symbol versions.
#
# A library that fails is deleted, so it can't be installed by mistake.
foreach(var library nm symbols glibc)
    if(NOT DEFINED ${var})
        message(FATAL_ERROR "TggCheck.cmake: -D ${var}=... is required")
    endif()
endforeach()

if(macos)
    execute_process(COMMAND "${nm}" -m --undefined-only "${library}"
        OUTPUT_VARIABLE undefined RESULT_VARIABLE failed ERROR_VARIABLE error)
else()
    execute_process(COMMAND "${nm}" -D --undefined-only "${library}"
        OUTPUT_VARIABLE undefined RESULT_VARIABLE failed ERROR_VARIABLE error)
endif()
if(failed)
    message(FATAL_ERROR "TggCheck.cmake: ${nm} failed on ${library}: ${error}")
endif()
file(READ "${symbols}" exported)

set(problems)
string(REPLACE "\n" ";" lines "${undefined}")
# "(undefined) external _name (from libSystem)": the name, less its '_', and
# where it comes from, written the way the ELF lines below are read.
set(macos_lines)
foreach(line IN LISTS lines)
    if(macos AND line MATCHES "\\(undefined\\) (weak )?external _([^ ]+)( \\(from ([^)]+)\\))?")
        if(NOT CMAKE_MATCH_4 STREQUAL "libSystem")
            list(APPEND macos_lines " U ${CMAKE_MATCH_2}")
        endif()
    endif()
endforeach()
if(macos)
    set(lines "${macos_lines}")
endif()
foreach(line IN LISTS lines)
    if(NOT line MATCHES "^ *[Uw] +([^@ ]+)(@+([^ ]+))?$")
        continue()
    endif()
    set(name "${CMAKE_MATCH_1}")
    set(version "${CMAKE_MATCH_3}")
    if(version MATCHES "^GLIBC_([0-9.]+)$")
        # Weak references too: the dynamic linker checks their versions as well.
        if(CMAKE_MATCH_1 VERSION_GREATER glibc)
            list(APPEND problems
                "${name} needs glibc ${CMAKE_MATCH_1}, and the game runs on glibc ${glibc} and later")
        endif()
    elseif(NOT version AND NOT name MATCHES "^(__gmon_start__|_ITM_.*)$")
        string(FIND "${exported}" "\ndata ${name}\n" data)
        string(FIND "${exported}" "\nfunc ${name} " func)
        if(func EQUAL -1)
            string(FIND "${exported}" "\nfunc ${name}\n" func)
        endif()
        if(NOT data EQUAL -1)
            list(APPEND problems
                "${name} is a game variable no header declares cleanly, so the mod cannot reach it by name: point at it with TGG_GAME_SYMBOL(pointer, \"${name}\")")
        elseif(NOT func EQUAL -1)
            list(APPEND problems "${name} is a game function the mod declared itself, outside the SDK")
        else()
            list(APPEND problems "${name} isn't something the game exports (symbols.txt)")
        endif()
    endif()
endforeach()

if(problems)
    file(REMOVE "${library}")
    list(JOIN problems "\n  " problems)
    message(FATAL_ERROR "${library} wouldn't load:\n  ${problems}\n"
        "Mods can use the game's own functions and variables and the C library. "
        "The GameCube SDK functions the game calls (OS*, VI*, GX*, PAD*) are the port's "
        "(see https://textures.gg/docs/mods/latest/ship/debugging#refused-mods)")
endif()
