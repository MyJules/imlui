# Runs the test host (imlui_smoke_host) alone, as smoke_run.cmake does, with `--screenshot` and the script's own
# arguments: it must save the window once the UI settled and quit by itself with 0, pass the arguments after `--` (and
# the ones imlui doesn't take) to the script in UTF-8, and have the script's screenshot() save the first frame too.
# Both files must be PNGs of the window's 480 x 360 dp at least (physical pixels: more on a scaled display).
#
#   cmake -DEXE=<executable> -DWORK=<scratch folder> [-DRENDERER=opengl] -P screenshot_run.cmake
file(REMOVE_RECURSE ${WORK})
file(MAKE_DIRECTORY ${WORK})
cmake_path(GET EXE PARENT_PATH bin)
cmake_path(GET EXE FILENAME exe_name)
file(GLOB dlls ${bin}/*.dll ${bin}/*.pak)
file(COPY ${EXE} ${dlls} DESTINATION ${WORK})

set(ENV{IMLUI_DEV_PATHS} 0)
if(RENDERER)
    set(ENV{IMLUI_RENDERER} ${RENDERER})
endif()
execute_process(COMMAND ${WORK}/${exe_name} --screenshot ${WORK}/settled.png --mode demo -- --lua-screenshot
                        ${WORK}/first.png "wörld"
                WORKING_DIRECTORY ${WORK}
                RESULT_VARIABLE result
                OUTPUT_VARIABLE out
                ERROR_VARIABLE out
                TIMEOUT 60
                ENCODING UTF8)
message("${out}")
if(NOT result EQUAL 0)
    message(FATAL_ERROR "${exe_name} exited with '${result}'")
endif()
foreach(line "smoke: args [--mode|demo|--lua-screenshot|${WORK}/first.png|wörld]" "screenshot saved to "
             "smoke: lua screenshot saved to ${WORK}/first.png")
    string(FIND "${out}" "${line}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "${exe_name} didn't log '${line}'")
    endif()
endforeach()
foreach(level error critical)
    string(FIND "${out}" "] [${level}]" found)
    if(NOT found EQUAL -1)
        message(FATAL_ERROR "${exe_name} logged an error")
    endif()
endforeach()
foreach(png settled first)
    set(file ${WORK}/${png}.png)
    if(NOT EXISTS ${file})
        message(FATAL_ERROR "${png}.png wasn't written")
    endif()
    # The signature, then IHDR's width and height (big-endian) at bytes 16..23.
    file(READ ${file} head LIMIT 24 HEX)
    string(SUBSTRING "${head}" 0 16 signature)
    if(NOT signature STREQUAL "89504e470d0a1a0a")
        message(FATAL_ERROR "${png}.png isn't a PNG")
    endif()
    string(SUBSTRING "${head}" 32 8 width_hex)
    string(SUBSTRING "${head}" 40 8 height_hex)
    math(EXPR width "0x${width_hex}")
    math(EXPR height "0x${height_hex}")
    if(width LESS 480 OR height LESS 360)
        message(FATAL_ERROR "${png}.png is ${width}x${height}, smaller than the window's 480x360 dp")
    endif()
    message("${png}.png: ${width}x${height}")
endforeach()
