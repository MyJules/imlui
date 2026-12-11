# The skin test kit as CTests (docs/development.md, "The skin test kit"). imlui's CMakeLists.txt includes this file, and
# so does the installed package's imluiConfig.cmake, so an app or a third party that makes a skin calls it after
# add_subdirectory / FetchContent_MakeAvailable / find_package.
#
#   imlui_add_skin_tests(<target> SKINS <skin>... [ICONS <pack>...] [LABELS <label>...] [SOURCES <file>...])
#
#     Makes the executable <target>: a GoogleTest program that runs every check of the skin test kit
#     (imlui.testing.skin_tests, in imlui::testing) on each skin SKINS names, a test per check and skin,
#     `SkinTest.<Check>/<skin>` (its main() is skin_tests_main.cpp, shipped with these helpers). The program links those
#     skins (imlui_set_skins: each a name declared with imlui_skin or imlui_add_skin, imlui's `material` and `fluent` or
#     the app's own) and each is tested; the checks that switch between skins (SkinSwitch) go through all of them, so
#     name together the skins an app ships together. ICONS: the icon packs it links besides its skins', as
#     imlui_set_skins' ICONS. SOURCES: more sources of the program (none needed). The executable links imlui::testing
#     and GoogleTest: imlui's (imlui::gtest), else the project's GTest::gtest.
#
#     Registers the tests with gtest_discover_tests (DISCOVERY_MODE PRE_TEST: listed when ctest runs), with the labels
#     `skin` and LABELS. Cross-compiling (Android, the web), ctest can't run <target>: it is built, nothing is
#     registered.
include_guard(GLOBAL)

# skin_tests_main.cpp: next to this file in an installed package, in src/testing/ in imlui's tree. A global property:
# the function runs in the app's directories, which don't see this file's variables.
if(EXISTS ${CMAKE_CURRENT_LIST_DIR}/skin_tests_main.cpp)
    set_property(GLOBAL PROPERTY IMLUI_SKIN_TESTS_MAIN ${CMAKE_CURRENT_LIST_DIR}/skin_tests_main.cpp)
else()
    set_property(GLOBAL PROPERTY IMLUI_SKIN_TESTS_MAIN ${CMAKE_CURRENT_LIST_DIR}/../src/testing/skin_tests_main.cpp)
endif()

function(imlui_add_skin_tests target)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "" "SKINS;ICONS;LABELS;SOURCES")
    set(caller "imlui_add_skin_tests(${target})")
    if(arg_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "${caller}: unknown arguments ${arg_UNPARSED_ARGUMENTS}")
    endif()
    if(NOT arg_SKINS)
        message(FATAL_ERROR "${caller}: SKINS names the skins to test (imlui_skin, imlui_add_skin)")
    endif()
    if(TARGET ${target})
        message(FATAL_ERROR "${caller}: a target ${target} exists already")
    endif()
    if(NOT TARGET imlui::testing)
        message(FATAL_ERROR "${caller}: the target imlui::testing doesn't exist")
    endif()
    if(TARGET imlui::gtest)
        set(gtest imlui::gtest)
    elseif(TARGET GTest::gtest)
        set(gtest GTest::gtest)
    else()
        message(FATAL_ERROR "${caller}: no GoogleTest (imlui::gtest, or the project's GTest::gtest)")
    endif()
    get_property(main GLOBAL PROPERTY IMLUI_SKIN_TESTS_MAIN)
    add_executable(${target} ${main} ${arg_SOURCES})
    target_link_libraries(${target} PRIVATE imlui::testing ${gtest})
    if(DEFINED arg_ICONS OR "ICONS" IN_LIST arg_KEYWORDS_MISSING_VALUES)
        imlui_set_skins(${target} ${arg_SKINS} ICONS ${arg_ICONS})
    else()
        imlui_set_skins(${target} ${arg_SKINS})
    endif()
    imlui_set_warnings(${target})
    imlui_set_hardening(${target})
    if(CMAKE_CROSSCOMPILING)
        message(STATUS "${caller}: no CTests when cross-compiling (${target} can't run on this machine)")
        return()
    endif()
    include(GoogleTest)
    gtest_discover_tests(${target} DISCOVERY_MODE PRE_TEST PROPERTIES LABELS "skin;${arg_LABELS}")
endfunction()
