# Runs lua-language-server's diagnostics (`--check`) on the scripts in tests/lua_check/ids with imlui's editor plugin,
# as an app's editor would (a .luarc.json naming the definitions folder as a library and its plugin.lua as the
# plugin), and compares what it reports with the scripts' marks: a line that ends with `-- expect: <code>[, <code>]`
# must get exactly those diagnostics (Warning level and above), every other line none. So the plugin declares the
# app-level ids (no undefined-global for them, and their element type: a mismatch is reported), leaves the scoped
# ones undeclared, and keeps the server's line numbers right after the declarations it inserts. Part of `lua_check`.
#
#   cmake -DLS=<lua-language-server> -DDEFS=<definitions folder> -DSRC=<scripts folder> -DWORK=<scratch folder>
#         -P lua_check_ids.cmake
file(REMOVE_RECURSE ${WORK})
file(MAKE_DIRECTORY ${WORK}/ws)
file(GLOB scripts RELATIVE ${SRC} ${SRC}/*.lua)
foreach(script ${scripts})
    file(COPY ${SRC}/${script} DESTINATION ${WORK}/ws)
endforeach()
file(WRITE ${WORK}/ws/.luarc.json "{
    \"runtime.version\": \"Lua 5.4\",
    \"runtime.plugin\": \"${DEFS}/plugin.lua\",
    \"workspace.library\": [\"${DEFS}\"]
}
")

# --trust_all_plugins: the server would otherwise ask (an editor asks the user once).
execute_process(COMMAND ${LS} --check=${WORK}/ws --checklevel=Warning --trust_all_plugins=true
                        --logpath=${WORK}/log --check_format=json --check_out_path=${WORK}/check.json
                RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE out)

set(expected "")
foreach(script ${scripts})
    file(STRINGS ${SRC}/${script} lines)
    set(n 0)
    foreach(line IN LISTS lines)
        math(EXPR n "${n} + 1")
        if(line MATCHES "-- expect: ([a-z, -]+)?$")
            string(REPLACE "," ";" codes "${CMAKE_MATCH_1}")
            foreach(code ${codes})
                string(STRIP "${code}" code)
                list(APPEND expected "${script}:${n}: ${code}")
            endforeach()
        endif()
    endforeach()
endforeach()

set(reported "")
if(EXISTS ${WORK}/check.json)
    file(READ ${WORK}/check.json json)
    string(JSON files ERROR_VARIABLE noFiles LENGTH "${json}")
    if(noFiles)
        set(files 0)
    endif()
    if(files GREATER 0)
        math(EXPR last "${files} - 1")
        foreach(f RANGE ${last})
            string(JSON uri MEMBER "${json}" ${f})
            string(REGEX REPLACE ".*/" "" script "${uri}")
            string(JSON count LENGTH "${json}" "${uri}")
            math(EXPR lastDiag "${count} - 1")
            foreach(d RANGE ${lastDiag})
                string(JSON code GET "${json}" "${uri}" ${d} code)
                string(JSON line GET "${json}" "${uri}" ${d} range start line)
                math(EXPR line "${line} + 1")
                list(APPEND reported "${script}:${line}: ${code}")
            endforeach()
        endforeach()
    endif()
endif()

list(SORT expected)
list(SORT reported)
if(NOT expected STREQUAL reported)
    list(JOIN expected "\n  " e)
    list(JOIN reported "\n  " r)
    message(FATAL_ERROR "lua-language-server with the editor plugin: the diagnostics don't match the marks.\n"
                        "Expected:\n  ${e}\nReported:\n  ${r}\n${out}")
endif()
list(LENGTH expected n)
message(STATUS "lua-language-server with the editor plugin: the ${n} expected diagnostics, nothing else")
