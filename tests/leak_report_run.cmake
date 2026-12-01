# The exit-time leak report of a debug build on Windows (imlui.platform.leak_report), end to end: runs the test
# executable on a test that leaks on purpose (it must print the report and exit with 3), on the same test with
# IMLUI_LEAK_REPORT=0 (exit 0, no report) and on a clean test (exit 0, no report). In a build without the debug CRT the
# report is off, and only the last two hold.
#
#   cmake -DEXE=<imlui_tests> -DSUPPORTED=<ON|OFF> -P leak_report_run.cmake
function(run_case filter expect_code expect_report)
    execute_process(COMMAND ${EXE} --gtest_also_run_disabled_tests --gtest_filter=${filter}
                    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE out TIMEOUT 60)
    message("${filter} (IMLUI_LEAK_REPORT=$ENV{IMLUI_LEAK_REPORT}): exit ${result}\n${out}")
    if(NOT result EQUAL expect_code)
        message(FATAL_ERROR "${filter}: exit code ${result}, expected ${expect_code}")
    endif()
    string(FIND "${out}" "[leak report] imlui_tests: " found)
    if(expect_report AND found EQUAL -1)
        message(FATAL_ERROR "${filter}: no leak report")
    elseif(NOT expect_report AND NOT found EQUAL -1)
        message(FATAL_ERROR "${filter}: a leak report where none was expected")
    endif()
    if(expect_report)
        # The leaked block itself: 24 bytes starting with its text.
        string(FIND "${out}" "24 bytes <deliberate leak" found)
        if(found EQUAL -1)
            message(FATAL_ERROR "${filter}: the report doesn't show the leaked block")
        endif()
    endif()
endfunction()

unset(ENV{IMLUI_LEAK_REPORT})
if(SUPPORTED)
    run_case(LeakReportTest.DISABLED_LeaksAtExit 3 TRUE)
else()
    run_case(LeakReportTest.DISABLED_LeaksAtExit 0 FALSE)
endif()
run_case(LeakReportTest.DISABLED_CleanAtExit 0 FALSE)
set(ENV{IMLUI_LEAK_REPORT} 0)
run_case(LeakReportTest.DISABLED_LeaksAtExit 0 FALSE)
