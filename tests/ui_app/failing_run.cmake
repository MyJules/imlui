# ui_tests.failing: runs imlui_ui_app_failing (EXE), whose UI tests fail on purpose (failing/), and checks what the
# runner prints and returns: --list, a filter by id, by substring and by glob, one that selects nothing, a usage error,
# and the full run (each failure reported, exit code 1).

# Runs EXE with the arguments after `expect` and checks its exit code is `expect`; the output goes to `out_var`.
function(run_exe out_var expect)
    execute_process(COMMAND ${EXE} ${ARGN} OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE result TIMEOUT 240)
    if(NOT result STREQUAL expect)
        message(FATAL_ERROR "`${EXE} ${ARGN}` exited with ${result}, expected ${expect}:\n${out}\n${err}")
    endif()
    string(REPLACE "\r" "" out "${out}")
    set(${out_var} "${out}" PARENT_SCOPE)
endfunction()

function(expect_line text line)
    string(FIND "${text}" "${line}" at)
    if(at EQUAL -1)
        message(FATAL_ERROR "expected the line\n  ${line}\nin\n${text}")
    endif()
endfunction()

function(expect_no_line text line)
    string(FIND "${text}" "${line}" at)
    if(NOT at EQUAL -1)
        message(FATAL_ERROR "didn't expect\n  ${line}\nin\n${text}")
    endif()
endfunction()

# --list: the files in name order, the tests in definition order; a file that doesn't load is listed alone.
run_exe(list 0 --list)
set(ids "broken_test.lua\nexpect_test.lua::passes\nexpect_test.lua::wrong value\nexpect_test.lua::missing element\n\
expect_test.lua::app script error\nexpect_test.lua::never ends\nexpect_test.lua::breaks the app on its way out\n\
expect_test.lua::expects an error that never comes\nexpect_test.lua::expects one error and gets another\n\
query_test.lua::ambiguous query\nquery_test.lua::no element matches\n")
if(NOT list STREQUAL ids)
    message(FATAL_ERROR "--list printed\n${list}\nexpected\n${ids}")
endif()

# A filter that is an id runs that test alone (not "passes" and others containing it).
run_exe(out 0 --filter "expect_test.lua::passes")
expect_line("${out}" "[       OK ] expect_test.lua::passes")
expect_line("${out}" "[==========] 1 UI test ran.")

# A substring, and a glob.
run_exe(out 0 --list --filter "wrong")
if(NOT out STREQUAL "expect_test.lua::wrong value\n")
    message(FATAL_ERROR "--filter wrong listed\n${out}")
endif()
run_exe(out 0 --list --filter "expect_test.lua::*s")
if(NOT out STREQUAL "expect_test.lua::passes\nexpect_test.lua::never ends\nexpect_test.lua::expects an error that never comes\n")
    message(FATAL_ERROR "--filter expect_test.lua::*s listed\n${out}")
endif()

# Nothing selected, and a usage error.
run_exe(out 1 --filter "no such test")
expect_line("${out}" "No UI test matches the filter 'no such test'")
run_exe(out 2 --bogus)

# Each failure, reported.
run_exe(out 1 --filter "wrong value")
expect_line("${out}" "expected 42, got 0")
expect_line("${out}" "[  FAILED  ] expect_test.lua::wrong value")
run_exe(out 1 --filter "missing element")
expect_line("${out}" "element 'no_such_element' is not on screen")
run_exe(out 1 --filter "app script error")
expect_line("${out}" "the Fail button failed")
expect_line("${out}" "[  FAILED  ] expect_test.lua::app script error")
run_exe(out 1 --filter "never ends")
expect_line("${out}" "the test rendered more than 200 frames")
run_exe(out 1 --filter "on its way out")
expect_line("${out}" "script errors after the test ended")
expect_line("${out}" "[  FAILED  ] expect_test.lua::breaks the app on its way out")
run_exe(out 1 --filter "never comes")
expect_line("${out}" "t:expectError: no script error containing \"nothing like this\" was reported")
run_exe(out 1 --filter "gets another")
expect_line("${out}" "the Fail button failed")
expect_line("${out}" "[  FAILED  ] expect_test.lua::expects one error and gets another")
run_exe(out 1 --filter "broken_test.lua")
expect_line("${out}" "loading test:/broken_test.lua")
expect_line("${out}" "[  FAILED  ] broken_test.lua")
run_exe(out 1 --filter "ambiguous query")
expect_line("${out}" "t:click: 6 elements match { type = \"Button\" } after 1000 ms: Button#increment \"Increment\", \
Button#explode \"Fail\", Button#pick \"Pick\", Button#pick \"Pick\", Button#pick \"Pick\", ... (1 more); narrow the \
query or pick one with index")
run_exe(out 1 --filter "no element matches")
expect_line("${out}" "t:click: no element matches { text = \"Nope\", type = \"Button\" } after 1000 ms")

# --repeat: a test that passes on some runs and fails on others is FLAKY (40 coin flips: all alike 1 in 2^39).
execute_process(COMMAND ${CMAKE_COMMAND} -E env IMLUI_UI_FLAKY=1 ${EXE} --repeat 40 --filter "a coin flip"
                OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE result TIMEOUT 240)
string(REPLACE "\r" "" out "${out}")
if(NOT result STREQUAL 1)
    message(FATAL_ERROR "--repeat 40 on the coin flip exited with ${result}, expected 1:\n${out}\n${err}")
endif()
expect_line("${out}" "[  FLAKY   ] flaky_test.lua::a coin flip (failed ")
expect_line("${out}" "the coin: expected 1, got 2")
run_exe(out 0 --repeat 3 --filter "passes")
expect_line("${out}" "[       OK ] expect_test.lua::passes")
run_exe(out 2 --repeat 0) # a usage error (the message goes to stderr)

# All of them: one passes, eight fail.
# All of them: one passes, ten fail.
run_exe(out 1)
expect_line("${out}" "[==========] Running 11 UI tests.")
expect_line("${out}" "[  PASSED  ] 1 test.")
expect_line("${out}" "[  FAILED  ] 10 tests, listed below:")
expect_no_line("${out}" "[  FAILED  ] expect_test.lua::passes")
