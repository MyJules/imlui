# The skin test kit as CTests (docs/development.md, "The skin test kit"). imlui's CMakeLists.txt includes this file, and
# so does the installed package's imluiConfig.cmake, so an app or a third party that makes a skin calls it after
# add_subdirectory / FetchContent_MakeAvailable / find_package.
#
#   imlui_add_skin_tests(<target> SKINS <skin>... [DESIGNS <lua-file>...] [ICONS <pack>...] [LABELS <label>...]
#                        [SOURCES <file>...] [FEATURES <feature>...] [REQUIRE_OWN <feature>...])
#
#     Makes the executable <target>: a GoogleTest program that runs every check of the skin test kit
#     (imlui.testing.skin_tests, in imlui::testing) on each skin SKINS names, a test per check and skin,
#     `SkinTest.<Check>/<skin>` (its main() is skin_tests_main.cpp, shipped with these helpers). The program links those
#     skins (imlui_set_skins: each a name declared with imlui_skin or imlui_add_skin, imlui's `material` and `fluent` or
#     the app's own) and each is tested; the checks that switch between skins (SkinSwitch) go through all of them, so
#     name together the skins an app ships together. DESIGNS: Lua scripts that register designs (`registerDesign`,
#     docs/theming.md "Designs from Lua"), relative to the current source folder: the program runs them first (each
#     with its folder at app:/), and checks every design they register as a skin, `SkinTest.<Check>/<design>`; the
#     designs' bases must be among SKINS. ICONS: the icon packs it links besides its skins', as
#     imlui_set_skins' ICONS. SOURCES: more sources of the program (none needed). FEATURES: the optional features it
#     links (imlui_set_features), so their controls are drawn under each skin (imlui_add_feature_tests passes its
#     feature for one declared with CONTROLS); the check FeatureLooks notes, per skin and feature, where its look comes
#     from (own, inherited from a BASE skin, neutral). REQUIRE_OWN: features (among FEATURES) each skin must have a
#     look of its own for: an inherited or neutral one fails FeatureLooks. The executable links imlui::testing and GoogleTest: imlui's
#     (imlui::gtest), else the project's GTest::gtest.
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
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "" "SKINS;DESIGNS;ICONS;LABELS;SOURCES;FEATURES;REQUIRE_OWN")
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
    set(designs "")
    foreach(design IN LISTS arg_DESIGNS)
        cmake_path(ABSOLUTE_PATH design BASE_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} NORMALIZE OUTPUT_VARIABLE file)
        if(NOT EXISTS ${file})
            message(FATAL_ERROR "${caller}: DESIGNS names ${design}, which doesn't exist (${file})")
        endif()
        list(APPEND designs ${file})
    endforeach()
    get_property(main GLOBAL PROPERTY IMLUI_SKIN_TESTS_MAIN)
    add_executable(${target} ${main} ${arg_SOURCES})
    if(designs)
        # '?' between the files (no file name on Windows has one): a ';' would split the definition, and a '|' is a pipe to
        # the shell that runs the compiler. The program reruns when a script changes (it reads
        # them at its start), not rebuilt.
        list(JOIN designs "?" joined)
        target_compile_definitions(${target} PRIVATE "IMLUI_SKIN_TEST_DESIGNS=\"${joined}\"")
    endif()
    foreach(feature IN LISTS arg_REQUIRE_OWN)
        if(NOT feature IN_LIST arg_FEATURES)
            message(FATAL_ERROR "${caller}: REQUIRE_OWN names ${feature}, which FEATURES doesn't")
        endif()
    endforeach()
    if(arg_REQUIRE_OWN)
        list(JOIN arg_REQUIRE_OWN " " joined)
        target_compile_definitions(${target} PRIVATE "IMLUI_SKIN_TEST_REQUIRE_OWN=\"${joined}\"")
    endif()
    target_link_libraries(${target} PRIVATE imlui::testing ${gtest})
    set(_IMLUI_FEATURES_QUIET ON) # a test program: its features in a VERBOSE line only
    imlui_set_features(${target} ${arg_FEATURES})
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
    gtest_discover_tests(${target} DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60 PROPERTIES LABELS "skin;${arg_LABELS}")
endfunction()
