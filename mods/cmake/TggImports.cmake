# Writes a mod's import object: what gives the game's functions and variables
# the mod uses their addresses (tgg/internal/import.h). tgg_add_mod runs it after the
# mod's sources are compiled:
#
#   cmake -D nm=<nm> -D "objects=<a.o|b.o>" -D out=<imports.c> -P TggImports.cmake
#
# The objects are joined with | because a list would split into separate arguments
# on the way here.
#
# The sources are compiled with game_imports.h, which renames each game
# function tgg_fn_<name> and turns each game variable into a pointer
# tgg_gd_<name>, so what a mod uses of the game is exactly the undefined names
# with those prefixes in its objects (tgg_gf_<name> too, the slot TGG_GAME_FN
# reads without taking the jump's address). The file defines each, with a record the
# loader reads.
#
# With -D sim_list=<sim-writes.txt> -D "subscribed=<event|...>" -D sim_out=<file>, it
# also writes the mod's record of what it changes in the simulation: each "call" in
# the list the objects call, and each "event" in it the mod subscribes to, one per
# line as the list has them. The package carries it (package-format.md).
foreach(var nm objects out)
    if(NOT DEFINED ${var})
        message(FATAL_ERROR "TggImports.cmake: -D ${var}=... is required")
    endif()
endforeach()

string(REPLACE "|" ";" objects "${objects}")
set(functions)
set(variables)
foreach(object IN LISTS objects)
    execute_process(COMMAND "${nm}" --undefined-only "${object}"
        OUTPUT_VARIABLE undefined RESULT_VARIABLE failed ERROR_VARIABLE error)
    if(failed)
        message(FATAL_ERROR "TggImports.cmake: ${nm} failed on ${object}: ${error}")
    endif()
    string(REPLACE "\n" ";" lines "${undefined}")
    foreach(line IN LISTS lines)
        # A Mach-O symbol carries a leading underscore, and Apple's nm lists
        # undefined names alone, without the "U".
        # tgg_gf_<name> is the slot itself, which TGG_GAME_FN reads.
        if(line MATCHES "^( *U )?_?tgg_(fn|gf)_([A-Za-z0-9_]+)$")
            list(APPEND functions "${CMAKE_MATCH_3}")
        elseif(line MATCHES "^( *U )?_?tgg_gd_([A-Za-z0-9_]+)$")
            list(APPEND variables "${CMAKE_MATCH_2}")
        endif()
    endforeach()
endforeach()
list(REMOVE_DUPLICATES functions)
list(REMOVE_DUPLICATES variables)
list(SORT functions)
list(SORT variables)

set(text "/* Written by TggImports.cmake: this mod's use of the game (tgg/internal/import.h). */\n#include \"tgg/internal/import.h\"\n")
foreach(name IN LISTS functions)
    string(APPEND text "TGG_IMPORT_FN(${name})\n")
endforeach()
foreach(name IN LISTS variables)
    string(APPEND text "TGG_IMPORT_DATA(${name})\n")
endforeach()
if(EXISTS "${out}")
    file(READ "${out}" old)
endif()
if(NOT "${old}" STREQUAL "${text}")
    file(WRITE "${out}" "${text}")
endif()

if(DEFINED sim_out)
    string(REPLACE "|" ";" subscribed "${subscribed}")
    set(sim "")
    file(STRINGS "${sim_list}" sim_lines)
    foreach(line IN LISTS sim_lines)
        if(line MATCHES "^call (.+)$" AND CMAKE_MATCH_1 IN_LIST functions)
            string(APPEND sim "${line}\n")
        elseif(line MATCHES "^event (.+)$" AND CMAKE_MATCH_1 IN_LIST subscribed)
            string(APPEND sim "${line}\n")
        endif()
    endforeach()
    set(old "")
    if(EXISTS "${sim_out}")
        file(READ "${sim_out}" old)
    endif()
    if(NOT old STREQUAL sim OR NOT EXISTS "${sim_out}")
        file(WRITE "${sim_out}" "${sim}")
    endif()
endif()
