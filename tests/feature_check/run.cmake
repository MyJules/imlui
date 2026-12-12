# The build's check of an app's scripts (imlui_rc --check-features, cmake/ImluiFeatures.cmake) on scripts/: the
# warnings it prints, with their lines, none for a name the scripts make their own, in a comment or in a string, and
# --strict failing.
#
#   cmake -DRC=<imlui_rc> -DWORK=<folder> -P run.cmake
set(dir ${CMAKE_CURRENT_LIST_DIR})
file(MAKE_DIRECTORY ${WORK})
execute_process(COMMAND ${RC} --check-features ${dir}/resources.lua ${dir}/names.txt ${WORK}/check.stamp
                RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE out)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "the check failed (${result}):\n${out}")
endif()
foreach(expected
        "scripts/main.lua:8: warning: DatePicker is the calendar feature's, which check_app doesn't link: add calendar to its FEATURES (imlui_add_app(check_app ... FEATURES calendar)) (1 more use in this file)"
        "scripts/main.lua:9: warning: Calendar is the calendar feature's"
        "scripts/main.lua:10: warning: playSound is the audio feature's")
    string(FIND "${out}" "${expected}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "no '${expected}' in:\n${out}")
    endif()
endforeach()
foreach(absent "own.lua" "notify" "audio feature's, which check_app doesn't link: add audio to its FEATURES (imlui_add_app(check_app ... FEATURES audio)) (")
    string(FIND "${out}" "${absent}" found)
    if(NOT found EQUAL -1)
        message(FATAL_ERROR "'${absent}' in:\n${out}")
    endif()
endforeach()
string(REGEX MATCHALL "warning:" warnings "${out}")
list(LENGTH warnings count)
if(NOT count EQUAL 3)
    message(FATAL_ERROR "${count} warnings, expected 3:\n${out}")
endif()
foreach(file check.stamp check.stamp.d)
    if(NOT EXISTS ${WORK}/${file})
        message(FATAL_ERROR "no ${file} written")
    endif()
endforeach()
file(READ ${WORK}/check.stamp.d depfile)
string(FIND "${depfile}" "scripts/own.lua" found)
if(found EQUAL -1)
    message(FATAL_ERROR "the dependency file doesn't list the scripts:\n${depfile}")
endif()

file(REMOVE ${WORK}/strict.stamp)
execute_process(COMMAND ${RC} --check-features --strict ${dir}/resources.lua ${dir}/names.txt ${WORK}/strict.stamp
                RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE out)
string(FIND "${out}" "scripts/main.lua:8: error: DatePicker is the calendar feature's" found)
if(result EQUAL 0 OR found EQUAL -1 OR EXISTS ${WORK}/strict.stamp)
    message(FATAL_ERROR "--strict didn't fail with the uses as errors (${result}), or wrote its stamp:\n${out}")
endif()
file(REMOVE_RECURSE ${WORK})
