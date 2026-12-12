# The build's check of an app's scripts (imlui_rc --check-features, cmake/ImluiFeatures.cmake) on scripts/: the
# warnings it prints, with their lines, none for a name the scripts make their own, in a comment or in a string, nor
# for one the program registers itself (--own), and --strict failing. Then the build step around it
# (cmake/ImluiFeatureCheck.cmake), with a stand-in for the program (program.cmake): the names it gives are left out,
# and a program that gives none leaves the scripts unchecked, with a note.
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
# The program's own names (own_names.txt, which it writes with its Lua definitions) aren't the feature's.
file(WRITE ${WORK}/own_names.txt "playSound\n")
execute_process(COMMAND ${RC} --check-features --own ${WORK}/own_names.txt ${dir}/resources.lua ${dir}/names.txt
                        ${WORK}/own.stamp
                RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE out)
string(REGEX MATCHALL "warning:" warnings "${out}")
list(LENGTH warnings count)
string(FIND "${out}" "playSound" found)
if(NOT result EQUAL 0 OR NOT count EQUAL 2 OR NOT found EQUAL -1)
    message(FATAL_ERROR "--own didn't leave playSound out (${result}, ${count} warnings):\n${out}")
endif()

# The build step: it asks the program (here a stand-in, which writes OWN's names to own_names.txt), then
# checks; a program that writes none leaves the scripts unchecked, with a note, and the build goes on.
set(script ${dir}/../../cmake/ImluiFeatureCheck.cmake)
foreach(own "playSound" "")
    file(REMOVE ${WORK}/step.stamp ${WORK}/step.stamp.d)
    execute_process(COMMAND ${CMAKE_COMMAND} "-DPROGRAM=${CMAKE_COMMAND};-DOWN=${own};-P;${dir}/program.cmake"
                            -DDEFS=${WORK}/defs -DRC=${RC} -DMANIFEST=${dir}/resources.lua -DNAMES=${dir}/names.txt
                            -DSTAMP=${WORK}/step.stamp -DSTRICT=OFF -P ${script}
                    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE out)
    string(REGEX MATCHALL "warning:" warnings "${out}")
    list(LENGTH warnings count)
    if(own)
        set(expected 2)
    else()
        set(expected 0)
    endif()
    string(FIND "${out}" "aren't checked" note)
    if(NOT result EQUAL 0 OR NOT count EQUAL expected OR NOT EXISTS ${WORK}/step.stamp
       OR NOT EXISTS ${WORK}/step.stamp.d OR (own AND NOT note EQUAL -1) OR (NOT own AND note EQUAL -1))
        message(FATAL_ERROR "the build step with own names '${own}' (${result}, ${count} warnings):\n${out}")
    endif()
endforeach()
file(REMOVE_RECURSE ${WORK})
