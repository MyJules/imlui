# The filedialogs feature, an add-on (cmake/ImluiFeatures.cmake, imlui_feature()): the file dialogs and the user's
# files (dialogs.cppm: the one that is open; user_file.cppm: reading and writing a file by its path), its Lua functions
# (lua_functions.cppm), its files (resources.lua: its Lua part and editor definitions) and linked.cpp, linked by a program
# that names `filedialogs` in its FEATURES. NAMES: its part's Lua functions, which a program without it turns into errors that name the feature.
imlui_feature(filedialogs DESCRIPTION "pickFile, pickSaveFile, pickFolder (the file dialogs), readFile and writeFile"
              NAMES pickFile pickFiles pickSaveFile pickFolder readFile writeFile)
# The system's dialogs (backends/gui.cppm: SDL's, the browser's picker), only in a program with both the file dialogs
# and a window: one for the terminal alone has no SDL. On Android, where an app always has a window, the files too are
# read through SDL (user_file.cppm).
imlui_feature_backend(filedialogs gui LINKS ext::sdl3)
# imlui's own picker (backends/tui.cppm; tui/folders.cppm: what it shows of the disk; tui/disk_calls.cppm: the threads
# it asks the disk on), only in a program with a terminal too: where there is the tui backend
# (src/imlui/features/tui/CMakeLists.txt).
if(NOT (ANDROID OR EMSCRIPTEN OR IOS))
    imlui_feature_backend(filedialogs tui MODULES backends/tui/folders.cppm backends/tui/disk_calls.cppm)
endif()
if(ANDROID)
    target_link_libraries(imlui_feature_filedialogs_core PRIVATE ext::sdl3)
endif()
# The browser's side (web/filedialogs.lib.js): its picker and the downloads of the files written, linked into a page
# whose program links the feature. It uses the core's $imluiFiles (web/imlui.lib.js).
if(EMSCRIPTEN)
    target_link_options(imlui_feature_filedialogs_core INTERFACE
                        "SHELL:--js-library \"${CMAKE_CURRENT_SOURCE_DIR}/web/filedialogs.lib.js\"")
    set_property(TARGET imlui_feature_filedialogs_core APPEND PROPERTY INTERFACE_LINK_DEPENDS
                 ${CMAKE_CURRENT_SOURCE_DIR}/web/filedialogs.lib.js)
endif()
