# Run by ctest (a TEST_INCLUDE_FILES script imlui_add_ui_tests writes, cmake/ImluiUiTests.cmake) each time it starts:
# lists the UI tests of IMLUI_UI_TESTS_EXE (`--list`) and adds a test per id, `<target>/<id>`, which runs
# `<exe> --filter <id>` (and IMLUI_UI_TESTS_ARGS), labelled IMLUI_UI_TESTS_LABELS. When the executable is missing or --list fails, adds one
# failing test, `<target>/discovery`, that says why.
set(_exe "${IMLUI_UI_TESTS_EXE}")
set(_target "${IMLUI_UI_TESTS_TARGET}")
set(_labels "${IMLUI_UI_TESTS_LABELS}")
set(_args "${IMLUI_UI_TESTS_ARGS}")

if(NOT EXISTS "${_exe}")
    add_test("${_target}/discovery" "${CMAKE_COMMAND}" -E echo "${_exe} isn't built")
    set_tests_properties("${_target}/discovery" PROPERTIES WILL_FAIL ON LABELS "${_labels}")
    return()
endif()

execute_process(COMMAND "${_exe}" --list
                OUTPUT_VARIABLE _out ERROR_VARIABLE _err RESULT_VARIABLE _result TIMEOUT 600)
if(NOT _result EQUAL 0)
    # Runs --list again as the test, so its output shows why.
    add_test("${_target}/discovery" "${_exe}" --list)
    set_tests_properties("${_target}/discovery" PROPERTIES LABELS "${_labels}")
    return()
endif()

string(REPLACE "\r" "" _out "${_out}")
string(REPLACE "\n" ";" _ids "${_out}")
foreach(_id IN LISTS _ids)
    if(_id STREQUAL "")
        continue()
    endif()
    add_test("${_target}/${_id}" "${_exe}" --filter "${_id}" ${_args})
    set_tests_properties("${_target}/${_id}" PROPERTIES LABELS "${_labels}")
endforeach()
