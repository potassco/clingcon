# Run a command and check its exit code and output.
#
# usage: cmake -DCODE=<code> -DOUTPUT=<regex> -P run.cmake -- <command>...

set(command)
set(found OFF)
math(EXPR last "${CMAKE_ARGC} - 1")
foreach(i RANGE ${last})
    if(found)
        list(APPEND command "${CMAKE_ARGV${i}}")
    elseif(CMAKE_ARGV${i} STREQUAL "--")
        set(found ON)
    endif()
endforeach()

execute_process(
    COMMAND ${command}
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error
    RESULT_VARIABLE code)
if(NOT code STREQUAL CODE OR NOT output MATCHES "${OUTPUT}")
    message(FATAL_ERROR "unexpected result: ${code}\n${output}\n${error}")
endif()
