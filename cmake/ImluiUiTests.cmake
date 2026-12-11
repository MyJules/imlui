# Scripted UI tests as CTests. imlui's CMakeLists.txt includes this file, and so does the installed package's
# imluiConfig.cmake, so an app calls it after add_subdirectory / FetchContent_MakeAvailable / find_package.
#
#   imlui_add_ui_tests(<target> [LABELS <label>...] [LUA_DEFINITIONS <dir>|NONE] [SNAPSHOTS <dir>]
#                      [SKINS <skin>...] [ICONS <pack>...])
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
#     SKINS <skin>...: the skins <target> links (imlui_set_skins, cmake/ImluiSkins.cmake), as imlui_add_app's SKINS:
#     give the app's choice, in the same order, so the tests run with the skins and the default design the app ships
#     (`SKINS material` for a Material-only app). Without it, <target>'s skins when already chosen (imlui_set_skins
#     called on it before this call), else the cache variable IMLUI_SKINS; no skin at all is a configure error.
#
#     ICONS <pack>...: the icon packs <target> links besides its skins', as imlui_add_app's ICONS (give the app's
#     choice too; `ICONS` alone or `ICONS ""`: none besides the skins'). Without it, the cache variable IMLUI_ICONS. Only
#     with SKINS, or when the skins aren't chosen yet (an error otherwise, `ICONS` alone included).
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
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "LUA_DEFINITIONS;SNAPSHOTS" "LABELS;SKINS;ICONS")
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
    # Its skins: SKINS, else its own already chosen (imlui_set_skins before this call), else IMLUI_SKINS (none at all
    # is an error); and its packs: ICONS (`ICONS ""` and `ICONS` alone mean none besides the skins'), else IMLUI_ICONS.
    set(icons_given OFF)
    if(DEFINED arg_ICONS OR "ICONS" IN_LIST arg_KEYWORDS_MISSING_VALUES)
        set(icons_given ON)
        set(icons "${arg_ICONS}")
    else()
        set(icons "${IMLUI_ICONS}")
    endif()
    get_target_property(chosen ${target} IMLUI_SKINS_CHOSEN)
    if(arg_SKINS)
        imlui_set_skins(${target} ${arg_SKINS} ICONS ${icons})
    elseif(NOT chosen)
        _imlui_resolve_skins(skins "imlui_add_ui_tests(${target})" ${target} "${IMLUI_SKINS}")
        imlui_set_skins(${target} ${skins} ICONS ${icons})
    elseif(icons_given)
        message(FATAL_ERROR "imlui_add_ui_tests(${target}): ICONS without SKINS, but its skins and packs are already "
                            "chosen (imlui_set_skins)")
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
