# ui_tests.watch and ui_tests.watch_failing (label `gl`: they open a window): runs EXE with ARGS (a ;-list) in the
# watch mode and checks its exit code is EXPECT, that every line of LINES (a ;-list) is in its output, that none of
# NOT_LINES is, and that every line of ERR_LINES is in its log (stderr).
execute_process(COMMAND ${EXE} ${ARGS} OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE result TIMEOUT 240)
string(REPLACE "\r" "" out "${out}")
if(NOT result STREQUAL EXPECT)
    message(FATAL_ERROR "`${EXE} ${ARGS}` exited with ${result}, expected ${EXPECT}:\n${out}\n${err}")
endif()
foreach(line IN LISTS LINES)
    string(FIND "${out}" "${line}" at)
    if(at EQUAL -1)
        message(FATAL_ERROR "expected the line\n  ${line}\nin\n${out}")
    endif()
endforeach()
foreach(line IN LISTS NOT_LINES)
    string(FIND "${out}" "${line}" at)
    if(NOT at EQUAL -1)
        message(FATAL_ERROR "didn't expect\n  ${line}\nin\n${out}")
    endif()
endforeach()
foreach(line IN LISTS ERR_LINES)
    string(FIND "${err}" "${line}" at)
    if(at EQUAL -1)
        message(FATAL_ERROR "expected the log line
  ${line}
in
${err}")
    endif()
endforeach()
