# Scripted UI tests as CTests. imlui's CMakeLists.txt includes this file, and so does the installed package's
# imluiConfig.cmake, so an app calls it after add_subdirectory / FetchContent_MakeAvailable / find_package.
#
#   imlui_add_ui_tests(<target> [LABELS <label>...] [LUA_DEFINITIONS <dir>|NONE] [SNAPSHOTS <dir>]
#                      [APP <app-target> | [SKINS <skin>...] [ICONS <pack>...] [FEATURES <feature>...]])
#
#     <target> is the app's UI test executable: a main() that runs imlui::testing::UiTests (module imlui.testing) on
#     the app's packages and its test scripts' packages (imlui_add_resources). Links it to imlui::testing, and
#     registers one CTest per UI test, found when ctest runs (like gtest_discover_tests' DISCOVERY_MODE PRE_TEST): ctest
#     runs `<target> --list`, which prints the test ids (`<file>::<name>`), and adds the test `<target>/<id>` that runs
#     `<target> --filter <id>`. The tests have the label `uitest` and the LABELS given. A file that doesn't load is
#     listed as `<file>` alone, a test that fails with the load error. When the executable isn't built, or --list
#     fails, one failing test `<target>/discovery` says so. An id may hold any character, `;`, `[` and `]`
#     included (the script reads --list line by line, never as a CMake list).
#
#     APP <app-target>: <target> links the skins and the icon packs the app's target chose, in the same order (its
#     properties IMLUI_SKINS and IMLUI_ICONS), so the tests run with the skins, the default design and the packs the
#     app ships, and the app's CMakeLists.txt names them once (`imlui_add_app(app ... SKINS fluent ICONS material)`,
#     `imlui_add_ui_tests(app_ui_tests APP app)`). The app may be made with imlui_add_app or with add_executable and
#     imlui_set_skins, before this call or after it, in this directory or another: when it hasn't chosen yet,
#     <target> takes its choice when it chooses (in the app's directory, which sees the skins' targets). <app-target>
#     may be another UI test program with an APP of its own: the choice passes along. An error, at the call, when the
#     app chooses or at the end of the configure: APP with SKINS or ICONS (APP is the one list), <target>'s skins
#     already chosen, no target <app-target>, an app that chose no skins, one that chose `none`, or APPs in a
#     cycle.
#
#     APP takes the app's backends and its features (its IMLUI_BACKENDS, IMLUI_FEATURES) too, when it names them (imlui_set_features), before this call
#     or after it.
#
#     FEATURES <feature>...: the features <target> links (imlui_set_features, cmake/ImluiFeatures.cmake), as
#     imlui_add_app's FEATURES, when there's no APP (an error with APP). Without APP or FEATURES, those already chosen
#     on <target>, else none: the core alone.
#
#     SKINS <skin>...: the skins <target> links (imlui_set_skins, cmake/ImluiSkins.cmake), as imlui_add_app's SKINS,
#     when there's no APP to take them from (give the app's choice, in the same order). Without APP or SKINS,
#     <target>'s skins when already chosen (imlui_set_skins called on it before this call), else the cache variable
#     IMLUI_SKINS; no skin at all is a configure error, and so is `none` (UI tests draw).
#
#     ICONS <pack>...: the icon packs <target> links besides its skins', as imlui_add_app's ICONS (give the app's
#     choice too; `ICONS` alone or `ICONS ""`: none besides the skins'). Without it, the cache variable IMLUI_ICONS. Only
#     with SKINS, or when the skins aren't chosen yet (an error otherwise, `ICONS` alone included).
#
#     BACKENDS <backend>...: what the CTests run the app in, of the backends the app has: `window`, `terminal` (the same
#     tests, in the terminal's cells and its skin; docs/ui-tests.md, "In the terminal"). Each test is a CTest in each, named
#     `<target>/<backend>/<id>` when there are several. Without it, the first one the app has. Without APP, they are the backends <target> links too (imlui_set_backends), unless it chose them before.
#
#     SNAPSHOTS <dir> (relative: to the current source dir): the folder of t:snapshot's golden images, passed to every
#     CTest as `--snapshots <dir>`. Without it the runner finds them in `__snapshots__` in the test files' source
#     folder, which a build without IMLUI_DEV_PATHS doesn't know.
#
#     Editor support: copies uitest.lua, the LuaLS definitions of what a test file sees (`test`, `expect`, `t`), into
#     the folder of the app's Lua definitions, at configure time: LUA_DEFINITIONS <dir> (relative: to the current
#     source dir), by default the folder the last imlui_add_lua_definitions call writes (so the .luarc.json it wrote
#     with LUARC already reads it). NONE, or no such call before this one, copies nothing.
#
#     Cross-compiling (Android), ctest would run <target> on the build machine, which can't: the executable is still
#     linked to imlui::testing (run it on the device by hand), but no CTest is registered and nothing is copied.
include_guard(GLOBAL)

# The script ctest runs to list the tests (ImluiUiTestsDiscover.cmake, next to this file in imlui's tree and in an
# installed package). A global property: the function runs in the app's directories, which don't see this file's
# variables.
set_property(GLOBAL PROPERTY IMLUI_UI_TESTS_DISCOVER ${CMAKE_CURRENT_LIST_DIR}/ImluiUiTestsDiscover.cmake)
# The test files' LuaLS definitions: next to this file in an installed package, src/testing/definitions/ in imlui's
# tree.
if(EXISTS ${CMAKE_CURRENT_LIST_DIR}/uitest.lua)
    set_property(GLOBAL PROPERTY IMLUI_UI_TESTS_DEFINITIONS ${CMAKE_CURRENT_LIST_DIR}/uitest.lua)
else()
    set_property(GLOBAL PROPERTY IMLUI_UI_TESTS_DEFINITIONS
                 ${CMAKE_CURRENT_LIST_DIR}/../src/testing/definitions/uitest.lua)
endif()

function(imlui_add_ui_tests target)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "LUA_DEFINITIONS;SNAPSHOTS;APP" "LABELS;SKINS;ICONS;FEATURES;BACKENDS")
    if(arg_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "imlui_add_ui_tests(${target}): unknown arguments ${arg_UNPARSED_ARGUMENTS}")
    endif()
    if(NOT TARGET ${target})
        message(FATAL_ERROR "imlui_add_ui_tests(${target}): no such target")
    endif()
    if(NOT TARGET imlui::testing)
        message(FATAL_ERROR "imlui_add_ui_tests(${target}): the target imlui::testing doesn't exist")
    endif()
    target_link_libraries(${target} PRIVATE imlui::testing)
    # Its skins: APP's, else SKINS, else its own already chosen (imlui_set_skins before this call), else IMLUI_SKINS
    # (none at all is an error); and its packs: APP's, else ICONS (`ICONS ""` and `ICONS` alone mean none besides the
    # skins'), else IMLUI_ICONS. Never `none`: UI tests draw.
    set(caller "imlui_add_ui_tests(${target})")
    set(icons_given OFF)
    if(DEFINED arg_ICONS OR "ICONS" IN_LIST arg_KEYWORDS_MISSING_VALUES)
        set(icons_given ON)
        set(icons "${arg_ICONS}")
    else()
        set(icons "${IMLUI_ICONS}")
    endif()
    get_target_property(chosen ${target} IMLUI_SKINS_CHOSEN)
    get_target_property(chosen_skins ${target} IMLUI_SKINS)
    if("APP" IN_LIST arg_KEYWORDS_MISSING_VALUES)
        message(FATAL_ERROR "${caller}: APP names no target")
    elseif(DEFINED arg_APP)
        # The app's choice, written once: SKINS or ICONS besides it would be a second list to keep in step.
        if(DEFINED arg_SKINS OR "SKINS" IN_LIST arg_KEYWORDS_MISSING_VALUES OR icons_given)
            message(FATAL_ERROR "${caller}: APP ${arg_APP} with SKINS or ICONS: APP takes the app's skins and packs, "
                                "SKINS and ICONS name them; give one or the other")
        endif()
        if(chosen)
            message(FATAL_ERROR "${caller}: APP ${arg_APP}, but its skins are already chosen (imlui_set_skins)")
        endif()
        if(DEFINED arg_FEATURES OR "FEATURES" IN_LIST arg_KEYWORDS_MISSING_VALUES)
            message(FATAL_ERROR "${caller}: APP ${arg_APP} with FEATURES: APP takes the app's features, FEATURES names "
                                "them; give one or the other")
        endif()
        _imlui_skins_from_app(${target} ${arg_APP})
    endif()
    get_target_property(backends_chosen ${target} IMLUI_BACKENDS)
    if(NOT DEFINED arg_APP AND arg_BACKENDS AND NOT backends_chosen)
        imlui_set_backends(${target} ${arg_BACKENDS})
    endif()
    # Its features: FEATURES (not with APP, which takes the app's), else those chosen before, else none.
    get_target_property(features_chosen ${target} IMLUI_FEATURES_CHOSEN)
    if(NOT DEFINED arg_APP AND (arg_FEATURES OR NOT features_chosen))
        set(_IMLUI_FEATURES_QUIET ON) # a test program: its features in a VERBOSE line only
        imlui_set_features(${target} ${arg_FEATURES})
    endif()
    if(DEFINED arg_APP)
    elseif(arg_SKINS)
        _imlui_resolve_skins(skins "${caller}" ${target} "${arg_SKINS}") # `none` is an error
        imlui_set_skins(${target} ${skins} ICONS ${icons})
    elseif(NOT chosen)
        _imlui_resolve_skins(skins "${caller}" ${target} "${IMLUI_SKINS}")
        imlui_set_skins(${target} ${skins} ICONS ${icons})
    elseif(icons_given)
        message(FATAL_ERROR "${caller}: ICONS without SKINS, but its skins and packs are already chosen "
                            "(imlui_set_skins)")
    elseif(chosen_skins STREQUAL "none")
        message(FATAL_ERROR "${caller}: its skins are `none` (imlui_set_skins), a program that draws no UI: UI tests "
                            "draw, so name their skins")
    endif()
    if(CMAKE_CROSSCOMPILING)
        message(STATUS "imlui_add_ui_tests(${target}): no CTests when cross-compiling (${target} can't run on this "
                       "machine)")
        return()
    endif()

    set(definitions_dir ${arg_LUA_DEFINITIONS})
    if(NOT definitions_dir)
        get_property(definitions_dir GLOBAL PROPERTY IMLUI_LUA_DEFINITIONS_DIR)
    elseif(NOT definitions_dir STREQUAL "NONE" AND NOT IS_ABSOLUTE "${definitions_dir}")
        set(definitions_dir ${CMAKE_CURRENT_SOURCE_DIR}/${definitions_dir})
    endif()
    get_property(definitions GLOBAL PROPERTY IMLUI_UI_TESTS_DEFINITIONS)
    if(definitions_dir AND NOT definitions_dir STREQUAL "NONE" AND EXISTS "${definitions}")
        file(MAKE_DIRECTORY ${definitions_dir})
        file(COPY_FILE ${definitions} ${definitions_dir}/uitest.lua ONLY_IF_DIFFERENT)
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${definitions})
    endif()

    get_property(discover GLOBAL PROPERTY IMLUI_UI_TESTS_DISCOVER)
    set(labels uitest ${arg_LABELS})
    set(args "")
    if(arg_SNAPSHOTS)
        cmake_path(ABSOLUTE_PATH arg_SNAPSHOTS BASE_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} NORMALIZE)
        set(args --snapshots ${arg_SNAPSHOTS})
    endif()
    set(dir ${CMAKE_CURRENT_BINARY_DIR}/imlui_ui_tests)
    # What the discovery script needs, per configuration with a multi-config generator (the executable's path differs).
    set(content "set(IMLUI_UI_TESTS_EXE [==[$<TARGET_FILE:${target}>]==])
set(IMLUI_UI_TESTS_TARGET [==[${target}]==])
set(IMLUI_UI_TESTS_LABELS [==[${labels}]==])
set(IMLUI_UI_TESTS_ARGS [==[${args}]==])
set(IMLUI_UI_TESTS_BACKENDS [==[${arg_BACKENDS}]==])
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
