# Runs an app host the way a build step or CI job asks for its editor definitions: copied alone into an empty folder
# (like smoke_run.cmake, IMLUI_DEV_PATHS=0), once with `--lua-defs <dir>` and once with IMLUI_LUA_DEFS=<dir>. Each run
# must exit with 0 without opening a window, log no error, and write imlui.lua (the DSL's definitions, from the
# library's files), types.lua with the built-in elements and the host's own type (`Probe` in the test host), the
# editor plugin plugin.lua (from the library's files), and feature_<name>.lua for each of the FEATURES the host links
# (from the feature's files), and no other feature's file: one a feature it doesn't link left there is removed.
#
#   cmake -DEXE=<executable> -DWORK=<scratch folder> [-DFEATURES=<name>,...] -P lua_definitions_run.cmake
file(REMOVE_RECURSE ${WORK})
file(MAKE_DIRECTORY ${WORK})
cmake_path(GET EXE PARENT_PATH bin)
cmake_path(GET EXE FILENAME exe_name)
file(GLOB dlls ${bin}/*.dll ${bin}/*.pak) # and the archives a packed build ships
file(COPY ${EXE} ${dlls} DESTINATION ${WORK})
set(ENV{IMLUI_DEV_PATHS} 0)
# Work the host starts while it sets up (a background task, a post; see the host) must not outlive the run: a debug
# build's exit leak report would list it.
set(ENV{IMLUI_SMOKE_SETUP_WORK} 1)

function(check_run dir)
    execute_process(COMMAND ${WORK}/${exe_name} ${ARGN}
                    WORKING_DIRECTORY ${WORK}
                    RESULT_VARIABLE result
                    OUTPUT_VARIABLE out
                    ERROR_VARIABLE out
                    TIMEOUT 60)
    message("${out}")
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "${exe_name} exited with '${result}'")
    endif()
    string(FIND "${out}" "[leak report]" found)
    if(NOT found EQUAL -1)
        message(FATAL_ERROR "${exe_name} left memory live at exit (the leak report above)")
    endif()
    foreach(level error critical)
        string(FIND "${out}" "] [${level}]" found)
        if(NOT found EQUAL -1)
            message(FATAL_ERROR "${exe_name} logged an error")
        endif()
    endforeach()
    foreach(expect "Lua definitions written to" "${dir}")
        string(FIND "${out}" "${expect}" found)
        if(found EQUAL -1)
            message(FATAL_ERROR "${exe_name} didn't log '${expect}'")
        endif()
    endforeach()
    file(READ ${WORK}/${dir}/imlui.lua prelude)
    file(READ ${WORK}/${dir}/types.lua types)
    file(READ ${WORK}/${dir}/plugin.lua plugin)
    string(FIND "${plugin}" "rawset(_ENV, \"OnSetText\"" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "${dir}/plugin.lua isn't the editor plugin")
    endif()
    foreach(expect "---@meta imlui" "function state(init) end")
        string(FIND "${prelude}" "${expect}" found)
        if(found EQUAL -1)
            message(FATAL_ERROR "${dir}/imlui.lua lacks '${expect}'")
        endif()
    endforeach()
    foreach(expect "function Button(props) end" "function Probe(props) end" "---@class ProbeProps: ElementProps")
        string(FIND "${types}" "${expect}" found)
        if(found EQUAL -1)
            message(FATAL_ERROR "${dir}/types.lua lacks '${expect}'")
        endif()
    endforeach()
    foreach(feature IN LISTS features)
        if(NOT EXISTS ${WORK}/${dir}/feature_${feature}.lua)
            message(FATAL_ERROR "${dir}/feature_${feature}.lua wasn't written (the host links the feature)")
        endif()
    endforeach()
    if(EXISTS ${WORK}/${dir}/feature_stale.lua)
        message(FATAL_ERROR "${dir}/feature_stale.lua, a feature's file the host doesn't link, wasn't removed")
    endif()
endfunction()

string(REPLACE "," ";" features "${FEATURES}")
# A definitions file of a feature this host doesn't link, left by an earlier build: the run removes it.
file(WRITE ${WORK}/defs/feature_stale.lua "---@meta\n")
check_run(defs --lua-defs defs)
set(ENV{IMLUI_LUA_DEFS} from-env)
check_run(from-env)
