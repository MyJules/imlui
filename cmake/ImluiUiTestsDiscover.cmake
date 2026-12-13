# Run by ctest (a TEST_INCLUDE_FILES script imlui_add_ui_tests writes, cmake/ImluiUiTests.cmake) each time it starts:
# lists the UI tests of IMLUI_UI_TESTS_EXE (`--list`) and adds a test per id, `<target>/<id>`, which runs
# `<exe> --filter <id>` (and IMLUI_UI_TESTS_ARGS), labelled IMLUI_UI_TESTS_LABELS; with several
# IMLUI_UI_TESTS_BACKENDS a test in each, `<target>/<backend>/<id>`. When the executable is missing or
# --list fails, adds one failing test, `<target>/discovery`, that says why.
set(_exe "${IMLUI_UI_TESTS_EXE}")
set(_target "${IMLUI_UI_TESTS_TARGET}")
set(_labels "${IMLUI_UI_TESTS_LABELS}")
set(_args "${IMLUI_UI_TESTS_ARGS}")
set(_backends "${IMLUI_UI_TESTS_BACKENDS}")

if(NOT EXISTS "${_exe}")
    add_test("${_target}/discovery" "${CMAKE_COMMAND}" -E echo "${_exe} isn't built")
    set_tests_properties("${_target}/discovery" PROPERTIES WILL_FAIL ON LABELS "${_labels}")
    return()
endif()

# The tests of one backend ("": the program's first). Each lists its own: a test file may ask inTerminal what to test.
function(_imlui_discover_ui_tests backend prefix)
    set(_run "${_exe}")
    if(NOT backend STREQUAL "")
        list(APPEND _run --backend ${backend})
    endif()
    # UTF-8: the ids as the executable prints them (by default CMake may read the output in the console's code page).
    execute_process(COMMAND ${_run} --list ENCODING UTF-8
                    OUTPUT_VARIABLE _out ERROR_VARIABLE _err RESULT_VARIABLE _result TIMEOUT 600)
    if(NOT _result EQUAL 0)
        # Runs --list again as the test, so its output shows why.
        add_test("${prefix}/discovery" ${_run} --list)
        set_tests_properties("${prefix}/discovery" PROPERTIES LABELS "${_labels}")
        return()
    endif()

    # One id per line, read line by line, never as a CMake list: a test's name may hold the list separator `;`, and a
    # `[` or `]` would join list elements up to its pair. Each id stays one quoted argument, whatever it holds.
    string(REPLACE "\r" "" _out "${_out}")
    while(NOT _out STREQUAL "")
        string(FIND "${_out}" "\n" _end)
        if(_end EQUAL -1)
            set(_id "${_out}")
            set(_out "")
        else()
            string(SUBSTRING "${_out}" 0 ${_end} _id)
            math(EXPR _end "${_end} + 1")
            string(SUBSTRING "${_out}" ${_end} -1 _out)
        endif()
        if(_id STREQUAL "")
            continue()
        endif()
        add_test("${prefix}/${_id}" ${_run} --filter "${_id}" ${_args})
        set_tests_properties("${prefix}/${_id}" PROPERTIES LABELS "${_labels}")
    endwhile()
endfunction()

list(LENGTH _backends _count)
if(_count LESS 2)
    _imlui_discover_ui_tests("${_backends}" "${_target}")
else()
    foreach(_backend IN LISTS _backends)
        _imlui_discover_ui_tests(${_backend} "${_target}/${_backend}")
    endforeach()
endif()
