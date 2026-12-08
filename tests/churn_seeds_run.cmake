# The ctest churn_seeds.environment: lists the tests of BUILD (`ctest -N`) with IMLUI_CHURN_SEED set, twice, and fails
# unless each time the randomized churn has exactly the seeds the variable names (churn_seeds.cmake).
#
#   cmake -DCTEST=<ctest> -DBUILD=<tests' build folder> -DCONFIG=<configuration> -P churn_seeds_run.cmake
foreach(seeds "7,9" "41-43")
    if(seeds STREQUAL "7,9")
        set(expected seed7 seed9)
    else()
        set(expected seed41 seed42 seed43)
    endif()
    set(ENV{IMLUI_CHURN_SEED} ${seeds})
    execute_process(COMMAND ${CTEST} --test-dir ${BUILD} -C ${CONFIG} -N -R "LeakRandomChurnSeed"
                    OUTPUT_VARIABLE out ERROR_VARIABLE out RESULT_VARIABLE result TIMEOUT 100)
    string(REGEX MATCHALL "seed[0-9]+" listed "${out}")
    if(NOT result EQUAL 0 OR NOT listed STREQUAL expected)
        message(FATAL_ERROR "IMLUI_CHURN_SEED=${seeds}: ctest has '${listed}', not '${expected}' (${result})\n${out}")
    endif()
endforeach()
