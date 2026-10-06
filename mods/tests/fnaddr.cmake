# Runs tgg-fnaddr on a stand-in mod's object and checks what it says:
#
#   cmake -D tool=<tgg-fnaddr> -D object=<mod.o> -D "names=<game functions>" -P fnaddr.cmake
#
# Each site is one warning line naming the game function whose address is
# taken; names lists them in order, none for a mod that takes none.
execute_process(COMMAND "${tool}" "${object}"
    RESULT_VARIABLE failed ERROR_VARIABLE text OUTPUT_VARIABLE out)
if(failed OR NOT "${out}" STREQUAL "")
    message(FATAL_ERROR "tgg-fnaddr failed on ${object}: ${out}${text}")
endif()
string(REPLACE ";" "," text "${text}")
set(found)
string(REGEX MATCHALL "warning: [^\n]*takes the address of [A-Za-z_0-9]+" lines "${text}")
foreach(line IN LISTS lines)
    string(REGEX REPLACE ".*takes the address of ([A-Za-z_0-9]+)" "\\1" name "${line}")
    list(APPEND found "${name}")
endforeach()
list(SORT found)
set(want ${names})
list(SORT want)
string(REGEX MATCHALL "warning:" all "${text}")
list(LENGTH all n_all)
list(LENGTH found n_found)
if(NOT "${found}" STREQUAL "${want}" OR NOT n_all EQUAL n_found)
    message(FATAL_ERROR "${object}: expected sites for '${want}', got '${found}':\n${text}")
endif()
message(STATUS "${object}: sites '${found}'\n${text}")
