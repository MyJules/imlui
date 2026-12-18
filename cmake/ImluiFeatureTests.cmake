# A feature's tests on their own (docs/development.md, "Testing the features"): the feature and what it depends on,
# linked with the core and nothing else, so a test can't pass because another feature happens to be linked. imlui's
# CMakeLists.txt includes this file, and so does the installed package's imluiConfig.cmake, so an app or a third party
# that makes a feature tests it the same way.
#
#   imlui_add_feature_tests(<target> FEATURE <feature> SOURCES <file>... [SKINS <skin>...] [LINKS <target>...]
#                           [LABELS <label>...] [REQUIRE_OWN])
#
#     Makes the GoogleTest executable <target> from SOURCES (with GoogleTest's main), linking imlui::imlui, LINKS, the
#     feature <feature> and the features it declares (DEPENDS), and no other feature (imlui_set_features), and the
#     skins SKINS (imlui_set_skins; default: every declared skin, so the feature is tested under each skin a program may
#     link it with). Registers its tests with gtest_discover_tests (DISCOVERY_MODE PRE_TEST), labels `feature` and
#     LABELS. A feature declared with CONTROLS (elements a skin draws) also gets <target>_skins: the skin test kit
#     (imlui_add_skin_tests) on the same skins with the feature linked, label `feature` too; REQUIRE_OWN: each of those
#     skins must have a look of its own for the feature (imlui_add_skin_tests' REQUIRE_OWN). Cross-compiling (Android,
#     the web) the programs are built and no CTest is registered.
include_guard(GLOBAL)

function(imlui_add_feature_tests target)
    cmake_parse_arguments(PARSE_ARGV 1 arg "REQUIRE_OWN" "FEATURE" "SOURCES;SKINS;LINKS;LABELS")
    set(caller "imlui_add_feature_tests(${target})")
    if(arg_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "${caller}: unknown arguments ${arg_UNPARSED_ARGUMENTS}")
    endif()
    if(NOT arg_FEATURE)
        message(FATAL_ERROR "${caller}: FEATURE names the feature to test (imlui_feature, imlui_add_feature)")
    endif()
    if(NOT arg_SOURCES)
        message(FATAL_ERROR "${caller}: SOURCES names the test files")
    endif()
    if(TARGET imlui::gtest_main)
        set(gtest imlui::gtest_main)
    elseif(TARGET GTest::gtest_main)
        set(gtest GTest::gtest_main)
    else()
        message(FATAL_ERROR "${caller}: no GoogleTest (imlui::gtest_main, or the project's GTest::gtest_main)")
    endif()
    set(skins ${arg_SKINS})
    if(NOT skins)
        get_property(skins GLOBAL PROPERTY IMLUI_SKINS_DECLARED)
    endif()
    add_executable(${target} ${arg_SOURCES})
    target_link_libraries(${target} PRIVATE imlui::imlui ${arg_LINKS} ${gtest})
    set(_IMLUI_FEATURES_QUIET ON) # a test program: its features in a VERBOSE line only
    imlui_set_features(${target} ${arg_FEATURE})
    imlui_set_skins(${target} ${skins})
    imlui_set_warnings(${target})
    imlui_set_hardening(${target})
    get_property(controls GLOBAL PROPERTY _IMLUI_FEATURE_CONTROLS_${arg_FEATURE})
    if(controls)
        set(own "")
        if(arg_REQUIRE_OWN)
            set(own REQUIRE_OWN ${arg_FEATURE})
        endif()
        imlui_add_skin_tests(${target}_skins SKINS ${skins} FEATURES ${arg_FEATURE} ${own} LABELS feature ${arg_LABELS})
    endif()
    if(CMAKE_CROSSCOMPILING)
        message(STATUS "${caller}: no CTests when cross-compiling (${target} can't run on this machine)")
        return()
    endif()
    include(GoogleTest)
    gtest_discover_tests(${target} DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60
        PROPERTIES LABELS "feature;${arg_LABELS}")
endfunction()
