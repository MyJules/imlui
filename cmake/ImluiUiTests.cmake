# Scripted UI tests as CTests. imlui's CMakeLists.txt includes this file, and so does the installed package's
# imluiConfig.cmake, so an app calls it after add_subdirectory / FetchContent_MakeAvailable / find_package.
#
#   imlui_add_ui_tests(<target> [LABELS <label>...])
#
#     <target> is the app's UI test executable: a main() that runs imlui::testing::UiTests (module imlui.testing) on
#     the app's packages and its test scripts' packages (imlui_add_resources). Links it to imlui::testing, and
#     registers one CTest per UI test, found when ctest runs (like gtest_discover_tests' DISCOVERY_MODE PRE_TEST): ctest
#     runs `<target> --list`, which prints the test ids (`<file>::<name>`), and adds the test `<target>/<id>` that runs
#     `<target> --filter <id>`. The tests have the label `uitest` and the LABELS given. A file that doesn't load is
#     listed as `<file>` alone, a test that fails with the load error. When the executable isn't built, or --list
#     fails, one failing test `<target>/discovery` says so. Ids with `;` aren't supported (CMake's list separator).
include_guard(GLOBAL)

# The script ctest runs to list the tests (ImluiUiTestsDiscover.cmake, next to this file in imlui's tree and in an
# installed package). A global property: the function runs in the app's directories, which don't see this file's
# variables.
set_property(GLOBAL PROPERTY IMLUI_UI_TESTS_DISCOVER ${CMAKE_CURRENT_LIST_DIR}/ImluiUiTestsDiscover.cmake)

function(imlui_add_ui_tests target)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "" "LABELS")
    if(arg_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "imlui_add_ui_tests(${target}): unknown arguments ${arg_UNPARSED_ARGUMENTS}")
    endif()
    if(NOT TARGET ${target})
        message(FATAL_ERROR "imlui_add_ui_tests(${target}): no such target")
    endif()
    if(NOT TARGET imlui::testing)
        message(FATAL_ERROR "imlui_add_ui_tests(${target}): the target imlui::testing doesn't exist (an installed "
                            "imlui doesn't ship it yet: add imlui with add_subdirectory or FetchContent)")
    endif()
    target_link_libraries(${target} PRIVATE imlui::testing)

    get_property(discover GLOBAL PROPERTY IMLUI_UI_TESTS_DISCOVER)
    set(labels uitest ${arg_LABELS})
    set(dir ${CMAKE_CURRENT_BINARY_DIR}/imlui_ui_tests)
    # What the discovery script needs, per configuration with a multi-config generator (the executable's path differs).
    set(content "set(IMLUI_UI_TESTS_EXE [==[$<TARGET_FILE:${target}>]==])
set(IMLUI_UI_TESTS_TARGET [==[${target}]==])
set(IMLUI_UI_TESTS_LABELS [==[${labels}]==])
include([==[${discover}]==])
")
    get_property(multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
    if(multi_config)
        file(GENERATE OUTPUT ${dir}/${target}_$<CONFIG>.cmake CONTENT "${content}")
        file(WRITE ${dir}/${target}_include.cmake
             "if(NOT CTEST_CONFIGURATION_TYPE)
    add_test([==[${target}/discovery]==] [==[${CMAKE_COMMAND}]==] -E echo \"run ctest with -C <config>\")
    set_tests_properties([==[${target}/discovery]==] PROPERTIES WILL_FAIL ON LABELS [==[${labels}]==])
else()
    include([==[${dir}/${target}_]==]\${CTEST_CONFIGURATION_TYPE}.cmake)
endif()
")
    else()
        file(GENERATE OUTPUT ${dir}/${target}_discover.cmake CONTENT "${content}")
        file(WRITE ${dir}/${target}_include.cmake "include([==[${dir}/${target}_discover.cmake]==])\n")
    endif()
    set_property(DIRECTORY APPEND PROPERTY TEST_INCLUDE_FILES ${dir}/${target}_include.cmake)
endfunction()
