# Runs an executable alone, like a shipped release: copied into an empty folder with only the DLLs and .pak archives
# that sit next to it in the build (the ASan runtime in sanitizer builds; the library's imlui.pak in a packed build,
# IMLUI_PACK_RESOURCES=ON), no source tree (IMLUI_DEV_PATHS=0; only packages that aren't embedded still read their
# source folders), quitting after a few frames (IMLUI_EXIT_AFTER_FRAMES; the exit code is 1 when a script error was
# reported). Fails unless it exits with 0, logged EXPECT (where the entry script came from), logged no error and
# printed no leak report (debug builds on Windows). With RENDERER, it runs with IMLUI_RENDERER=<RENDERER> and must also
# log EXPECT_RENDERER. Its onQuit must log the renderer that renderer() names: the one asked for (none: the
# platform's default), no fallback. With RUNS, it runs with IMLUI_SMOKE_RUNS=<RUNS> (the test host runs its Engine that many times).
#
# With TITLE_BAR=0, it runs with IMLUI_SMOKE_TITLE_BAR=0 (the smoke app opens without the system title bar and draws a
# TitleBar) and must log that the window has none. With NO_TICK=1, it runs with IMLUI_SMOKE_NO_TICK=1 (the smoke app
# clears ui.__tick): no error may be reported for it. With MAXIMIZED=1, it runs with IMLUI_SMOKE_MAXIMIZED=1 (the smoke
# app's root opens maximized): its onQuit must still log the normal size, 480x360. With LIFECYCLE=1, it runs with
# IMLUI_SMOKE_LIFECYCLE=1 (the smoke app goes to the background and back, with a low-memory warning there): it must
# render no frame in the background, trim its memory, and render again once back. With TIMER_QUIT=1, it runs with
# IMLUI_SMOKE_TIMER_QUIT=1 and no frame limit: the host quits from a C++ timer while the app idles, and must exit. With
# DEVICE_LOSS=<how>, it runs with IMLUI_SMOKE_DEVICE_LOSS=<how> (the graphics device goes while the app draws; the smoke
# app's main.lua has the ways): the renderer must start again and the app go on with its images, or with `gone` the app
# must log the error and quit. With PERSIST=1, it runs with IMLUI_SMOKE_PERSIST=1 (the smoke app's root has
# `persist = true`) and its storage in WORK/storage, where a saved window of 600 x 400 waits: onQuit must log that size,
# and the file must be left as it was (the window didn't change). With MINIMIZED=1, it runs with IMLUI_SMOKE_MINIMIZED=1
# and no frame limit (the smoke app minimizes its window while it animates, restores it and closes): no frame may be
# laid out while it is minimized, its timers and onFrame must still run, and it must render again once restored.
#
#   cmake -DEXE=<executable> -DWORK=<scratch folder> -DEXPECT=<text> [-DRENDERER=gpu -DEXPECT_RENDERER=<text>]
#         [-DRUNS=2] [-DTITLE_BAR=0] [-DNO_TICK=1] [-DMAXIMIZED=1] [-DLIFECYCLE=1] [-DTIMER_QUIT=1]
#         [-DDEVICE_LOSS=simulated] [-DPERSIST=1] [-DMINIMIZED=1] -P smoke_run.cmake
file(REMOVE_RECURSE ${WORK})
file(MAKE_DIRECTORY ${WORK})
cmake_path(GET EXE PARENT_PATH bin)
cmake_path(GET EXE FILENAME exe_name)
file(GLOB dlls ${bin}/*.dll ${bin}/*.pak)
file(COPY ${EXE} ${dlls} DESTINATION ${WORK})

set(ENV{IMLUI_DEV_PATHS} 0)
if(TIMER_QUIT)
    set(ENV{IMLUI_SMOKE_TIMER_QUIT} 1)
    set(ENV{IMLUI_EXIT_AFTER_FRAMES} 1000000) # never: the timer ends it, or the TIMEOUT below
else()
    set(ENV{IMLUI_EXIT_AFTER_FRAMES} 5)
endif()
if(RENDERER)
    set(ENV{IMLUI_RENDERER} ${RENDERER})
endif()
if(RUNS)
    set(ENV{IMLUI_SMOKE_RUNS} ${RUNS})
endif()
if(TITLE_BAR STREQUAL "0")
    set(ENV{IMLUI_SMOKE_TITLE_BAR} 0)
endif()
if(NO_TICK)
    set(ENV{IMLUI_SMOKE_NO_TICK} 1)
endif()
if(MAXIMIZED)
    set(ENV{IMLUI_SMOKE_MAXIMIZED} 1)
endif()
if(LIFECYCLE)
    set(ENV{IMLUI_SMOKE_LIFECYCLE} 1)
endif()
if(MINIMIZED)
    set(ENV{IMLUI_SMOKE_MINIMIZED} 1)
    set(ENV{IMLUI_EXIT_AFTER_FRAMES} 1000000) # never: the app closes its window, or the TIMEOUT below
endif()
if(DEVICE_LOSS)
    set(ENV{IMLUI_SMOKE_DEVICE_LOSS} ${DEVICE_LOSS})
    set(ENV{IMLUI_EXIT_AFTER_FRAMES} 60)
endif()
set(quit_size 480x360)
if(PERSIST)
    set(ENV{IMLUI_SMOKE_PERSIST} 1)
    set(ENV{IMLUI_STORAGE_DIR} ${WORK}/storage)
    set(saved_window "{ width = 600, height = 400, maximized = false, fullscreen = false, zoom = 1.25 }\n")
    file(WRITE ${WORK}/storage/imlui-window.lua "${saved_window}")
    set(quit_size 600x400)
endif()
execute_process(COMMAND ${WORK}/${exe_name}
                WORKING_DIRECTORY ${WORK}
                RESULT_VARIABLE result
                OUTPUT_VARIABLE out
                ERROR_VARIABLE out
                TIMEOUT 90)
message("${out}")
if(NOT result EQUAL 0)
    message(FATAL_ERROR "${exe_name} exited with '${result}'")
endif()
string(FIND "${out}" "${EXPECT}" found)
if(found EQUAL -1)
    message(FATAL_ERROR "${exe_name} didn't log '${EXPECT}'")
endif()
# The smoke app's onQuit: called once the loop ended, with the window's normal size (its root's, or the saved one).
string(FIND "${out}" "smoke: quit at ${quit_size}" found)
if(found EQUAL -1)
    message(FATAL_ERROR "${exe_name} didn't run its onQuit callback with the window's normal size (${quit_size})")
endif()
if(PERSIST)
    file(READ ${WORK}/storage/imlui-window.lua saved_after)
    if(NOT saved_after STREQUAL saved_window)
        message(FATAL_ERROR "${exe_name} rewrote its saved window, which didn't change: ${saved_after}")
    endif()
endif()
if(EXPECT_RENDERER)
    string(FIND "${out}" "${EXPECT_RENDERER}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "${exe_name} didn't log '${EXPECT_RENDERER}'")
    endif()
endif()
# The smoke app's onQuit again: renderer() names the renderer asked for (none: "auto", Direct3D 12 on Windows and OpenGL
# elsewhere), without a fallback. "gpu" is whichever driver SDL picked.
if(NOT RENDERER AND CMAKE_HOST_WIN32)
    set(renderer_line "smoke: renderer gpu direct3d12, requested auto [(]")
elseif(NOT RENDERER)
    set(renderer_line "smoke: renderer opengl opengl, requested auto [(]")
elseif(RENDERER STREQUAL "opengl")
    set(renderer_line "smoke: renderer opengl opengl, requested opengl [(]")
elseif(RENDERER STREQUAL "gpu")
    set(renderer_line "smoke: renderer gpu [a-z0-9]+, requested gpu [(]")
else()
    set(renderer_line "smoke: renderer gpu ${RENDERER}, requested ${RENDERER} [(]")
endif()
if(NOT out MATCHES "${renderer_line}")
    message(FATAL_ERROR "${exe_name} didn't log a line matching '${renderer_line}' (renderer() in onQuit)")
endif()
if(TITLE_BAR STREQUAL "0")
    string(FIND "${out}" ", no title bar)" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "${exe_name} didn't open its window without the title bar")
    endif()
endif()
if(LIFECYCLE)
    foreach(line "app: in the background" "app: background: " "smoke: low memory, 0 frames in the background"
                 "low memory: released Lua" "app: in the foreground" "smoke: foreground, 0 frames in the background"
                 "smoke: rendered again after the foreground")
        string(FIND "${out}" "${line}" found)
        if(found EQUAL -1)
            message(FATAL_ERROR "${exe_name} didn't log '${line}'")
        endif()
    endforeach()
endif()
if(MINIMIZED)
    foreach(line "smoke: minimized, 0 frames rendered, timers ran, onFrame ran"
                 "smoke: rendered again after the restore")
        string(FIND "${out}" "${line}" found)
        if(found EQUAL -1)
            message(FATAL_ERROR "${exe_name} didn't log '${line}'")
        endif()
    endforeach()
endif()
if(DEVICE_LOSS)
    set(lines "smoke: image ready before the loss" "the graphics device was lost (")
    if(DEVICE_LOSS STREQUAL "gone")
        set(given_up "[error] the graphics device was lost and didn't come back after 7 tries: closing the app")
        list(APPEND lines "${given_up}" "at the end, no more frames")
    else()
        list(APPEND lines "the renderer started again (try " "smoke: image ready at the end, more frames")
    endif()
    foreach(line IN LISTS lines)
        string(FIND "${out}" "${line}" found)
        if(found EQUAL -1)
            message(FATAL_ERROR "${exe_name} didn't log '${line}'")
        endif()
    endforeach()
    if(DEVICE_LOSS STREQUAL "gone")
        string(REPLACE "${given_up}" "" out "${out}") # the one error it must log
    endif()
endif()
foreach(level error critical)
    string(FIND "${out}" "] [${level}]" found)
    if(NOT found EQUAL -1)
        message(FATAL_ERROR "${exe_name} logged an error")
    endif()
endforeach()
# A debug build on Windows prints what the process left allocated at exit (imlui.platform.leak_report).
string(FIND "${out}" "[leak report]" found)
if(NOT found EQUAL -1)
    message(FATAL_ERROR "${exe_name} leaked: see the [leak report] lines")
endif()
