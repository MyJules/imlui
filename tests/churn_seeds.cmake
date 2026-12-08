# Run by ctest each time it starts (a TEST_INCLUDE_FILES script tests/CMakeLists.txt writes, which sets CHURN_EXE, the
# test executable, CHURN_WORKING_DIR, and CHURN_CMAKE, the cmake command, as CMAKE_COMMAND is empty in ctest): adds the
# randomized churn's tests, one per seed (Seeds/LeakRandomChurnSeed.Churn/seed<n>, label `leak`). The seeds are those
# the executable lists now, as IMLUI_CHURN_SEED says now. gtest_discover_tests keeps its list until the executable
# changes, so it would run the seeds of the first ctest after a build, and pass, whatever was asked for since. When the
# executable is missing, or lists no seed, one failing test, `churn_seeds`, says so.
if(NOT EXISTS "${CHURN_EXE}")
    add_test(churn_seeds "${CHURN_CMAKE}" -E echo "${CHURN_EXE} isn't built")
    set_tests_properties(churn_seeds PROPERTIES WILL_FAIL ON LABELS leak)
    return()
endif()

set(churn_suite "Seeds/LeakRandomChurnSeed")
execute_process(COMMAND "${CHURN_EXE}" --gtest_list_tests "--gtest_filter=${churn_suite}.*"
                WORKING_DIRECTORY "${CHURN_WORKING_DIR}"
                OUTPUT_VARIABLE churn_list RESULT_VARIABLE churn_result TIMEOUT 60)
string(REGEX MATCHALL "Churn/seed[0-9]+" churn_tests "${churn_list}")
if(NOT churn_result EQUAL 0 OR churn_tests STREQUAL "")
    add_test(churn_seeds "${CHURN_CMAKE}" -E echo
             "${CHURN_EXE} lists no seed for IMLUI_CHURN_SEED='$ENV{IMLUI_CHURN_SEED}' (${churn_result})")
    set_tests_properties(churn_seeds PROPERTIES WILL_FAIL ON LABELS leak)
    return()
endif()

foreach(churn_test IN LISTS churn_tests)
    add_test("${churn_suite}.${churn_test}" "${CHURN_EXE}" "--gtest_filter=${churn_suite}.${churn_test}")
    set_tests_properties("${churn_suite}.${churn_test}" PROPERTIES
                         LABELS leak WORKING_DIRECTORY "${CHURN_WORKING_DIR}"
                         SKIP_REGULAR_EXPRESSION [==[\[  SKIPPED \]]==])
endforeach()
