# cmake -P with -D lsp= template= types= work=: a script template checks clean under
# --!strict against tgg.luau, laid out as tgg mod new leaves a new mod (build/tgg.luau)
file(REMOVE_RECURSE "${work}")
file(COPY "${template}/" DESTINATION "${work}")
file(MAKE_DIRECTORY "${work}/build")
file(COPY_FILE "${types}" "${work}/build/tgg.luau")
file(GLOB scripts RELATIVE "${work}" "${work}/scripts/*.luau")
execute_process(COMMAND "${lsp}" analyze --platform standard ${scripts}
    WORKING_DIRECTORY "${work}" RESULT_VARIABLE result)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "the template doesn't type-check")
endif()
