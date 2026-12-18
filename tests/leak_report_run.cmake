# The exit-time leak report of a debug build on Windows (imlui.platform.leak_report), end to end: runs the test
# executable on a test that leaks on purpose (it must print the report and exit with 3), on the same test with
# IMLUI_LEAK_REPORT=0 (exit 0, no report) and on a clean test (exit 0, no report). In a build without the debug CRT the
# report is off, and only the last two hold. With LeakSanitizer (AddressSanitizer on Linux), which reports leaks at
# exit itself whatever IMLUI_LEAK_REPORT says, the leaking test must end with its report and exit code 1 (ASan's), the
# clean one with neither.
#
#   cmake -DEXE=<imlui_tests> -DSUPPORTED=<1|0> -DLEAK_SANITIZER=<1|0> -P leak_report_run.cmake
#
# run_case(<filter> <expected exit code> <expected report: crt, lsan or none>)
function(run_case filter expect_code expect_report)
    execute_process(COMMAND ${EXE} --gtest_also_run_disabled_tests --gtest_filter=${filter}
                    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE out TIMEOUT 60)
    message("${filter} (IMLUI_LEAK_REPORT=$ENV{IMLUI_LEAK_REPORT}): exit ${result}\n${out}")
    if(NOT result EQUAL expect_code)
        message(FATAL_ERROR "${filter}: exit code ${result}, expected ${expect_code}")
    endif()
    string(FIND "${out}" "[leak report] imlui_tests: " crt_found)
    string(FIND "${out}" "ERROR: LeakSanitizer: detected memory leaks" lsan_found)
    if(expect_report STREQUAL "crt" AND crt_found EQUAL -1)
        message(FATAL_ERROR "${filter}: no leak report")
    elseif(NOT expect_report STREQUAL "crt" AND NOT crt_found EQUAL -1)
        message(FATAL_ERROR "${filter}: a leak report where none was expected")
    elseif(expect_report STREQUAL "lsan" AND lsan_found EQUAL -1)
        message(FATAL_ERROR "${filter}: no LeakSanitizer report")
    elseif(NOT expect_report STREQUAL "lsan" AND NOT lsan_found EQUAL -1)
        message(FATAL_ERROR "${filter}: a LeakSanitizer report where none was expected")
    endif()
    # The leaked block itself: 24 bytes, starting with its text in imlui's report.
    if(expect_report STREQUAL "crt")
        string(FIND "${out}" "24 bytes <deliberate leak" found)
    elseif(expect_report STREQUAL "lsan")
        string(FIND "${out}" "Direct leak of 24 byte(s) in 1 object(s)" found)
    else()
        set(found 0)
    endif()
    if(found EQUAL -1)
        message(FATAL_ERROR "${filter}: the report doesn't show the leaked block")
    endif()
endfunction()

if(LEAK_SANITIZER)
    # The exit code of a leak: AddressSanitizer's `exitcode` (1), which LeakSanitizer takes when it runs as part of it.
    set(leak_code 1)
    set(leak_report lsan)
    set(switched_off_code 1)
    set(switched_off_report lsan)
elseif(SUPPORTED)
    set(leak_code 3)
    set(leak_report crt)
    set(switched_off_code 0)
    set(switched_off_report none)
else()
    set(leak_code 0)
    set(leak_report none)
    set(switched_off_code 0)
    set(switched_off_report none)
endif()
unset(ENV{IMLUI_LEAK_REPORT})
run_case(LeakReportTest.DISABLED_LeaksAtExit ${leak_code} ${leak_report})
run_case(LeakReportTest.DISABLED_CleanAtExit 0 none)
set(ENV{IMLUI_LEAK_REPORT} 0)
run_case(LeakReportTest.DISABLED_LeaksAtExit ${switched_off_code} ${switched_off_report})
