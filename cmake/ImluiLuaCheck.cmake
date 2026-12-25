# The `lua_check` target: checks the Lua definitions with lua-language-server (`--check`), the editor's own
# diagnostics, and fails on any problem at Warning level or above. Only when imlui is the top-level project and the
# tests are built (CMakeLists.txt).
#
#   cmake --build build/clang-debug --target lua_check
#
# It checks what an app's editor sees: the definitions the test host writes (imlui_smoke_host_lua_definitions,
# tests/CMakeLists.txt, into <build>/tests/lua-definitions/): the hand-written src/resources/definitions/imlui.lua next
# to the generated types.lua, which declares the element classes and enums imlui.lua refers to. Checked alone,
# imlui.lua would report those as undefined. Then it checks the editor plugin there (plugin.lua) in the language
# server: tests/lua_check_ids.cmake runs it on the scripts in tests/lua_check/ids and compares the diagnostics with
# their `-- expect:` marks. Last, the whole repo as imlui's own editor sees it (the .luarc.json and .lua-definitions/
# the editor host writes at the root, tests/CMakeLists.txt; not when cross-compiling, which writes neither): the
# library's, the test runner's, the tests' and the samples' scripts, at Information level, with no diagnostic at all.
# lua-language-server's logs go to <build>/lua-check/. Skipped when lua-language-server isn't found. See
# docs/development.md, "Lua definitions check".
include_guard(GLOBAL)
find_program(IMLUI_LUA_LANGUAGE_SERVER NAMES lua-language-server)
if(NOT IMLUI_LUA_LANGUAGE_SERVER)
    message(STATUS "lua-language-server not found: no `lua_check` target")
    return()
endif()
if(NOT TARGET imlui_smoke_host_lua_definitions)
    return()
endif()
# What the sample app's UI tests are checked with: the editor host links every feature they use, the test host doesn't.
set(lua_check_uitest_definitions ${PROJECT_BINARY_DIR}/tests/lua-definitions)
set(lua_check_repo "")
if(TARGET imlui_editor_host_lua_definitions)
    set(lua_check_uitest_definitions ${PROJECT_SOURCE_DIR}/.lua-definitions)
    set(lua_check_repo COMMAND ${IMLUI_LUA_LANGUAGE_SERVER} --check=${PROJECT_SOURCE_DIR} --checklevel=Information
                               --trust_all_plugins=true --check_format=pretty
                               --logpath=${PROJECT_BINARY_DIR}/lua-check/repo)
endif()

add_custom_target(lua_check
    COMMAND ${IMLUI_LUA_LANGUAGE_SERVER} --check=${PROJECT_BINARY_DIR}/tests/lua-definitions --checklevel=Warning
            --logpath=${PROJECT_BINARY_DIR}/lua-check
    COMMAND ${CMAKE_COMMAND} -DLS=${IMLUI_LUA_LANGUAGE_SERVER} -DDEFS=${PROJECT_BINARY_DIR}/tests/lua-definitions
            -DSRC=${PROJECT_SOURCE_DIR}/tests/lua_check/ids -DWORK=${PROJECT_BINARY_DIR}/lua-check/ids
            -P ${PROJECT_SOURCE_DIR}/tests/lua_check_ids.cmake
    # The sample app's UI tests with the test files' definitions (uitest.lua): no diagnostic at all.
    COMMAND ${CMAKE_COMMAND} -DLS=${IMLUI_LUA_LANGUAGE_SERVER} -DDEFS=${lua_check_uitest_definitions}
            -DLIBS=${PROJECT_SOURCE_DIR}/src/testing/definitions -DSRC=${PROJECT_SOURCE_DIR}/tests/ui_app
            -DEXCLUDE=^failing/ -DWORK=${PROJECT_BINARY_DIR}/lua-check/uitest
            -P ${PROJECT_SOURCE_DIR}/tests/lua_check_ids.cmake
    ${lua_check_repo}
    WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
    COMMENT "lua-language-server --check on the Lua definitions, the editor plugin, the sample UI tests and the repo"
    VERBATIM)
add_dependencies(lua_check imlui_smoke_host_lua_definitions)
if(TARGET imlui_editor_host_lua_definitions)
    add_dependencies(lua_check imlui_editor_host_lua_definitions)
endif()
