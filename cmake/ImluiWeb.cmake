# imlui_add_app's web part (cmake/ImluiAndroid.cmake calls it when Emscripten compiles). imlui's CMakeLists.txt includes
# this file; an installed package doesn't have it: a web build takes imlui as source.
#
#   _imlui_setup_web_app(<target> <title> <icon> <pwa> <background>)
#
#     <target> becomes a folder to publish as it is, <runtime output dir>/<target>/ (the runtime output dir:
#     CMAKE_RUNTIME_OUTPUT_DIRECTORY, else the current binary dir): index.html (web/index.html.in with <title>),
#     index.js, index.wasm and icon.png (<icon>, a PNG). With <pwa> true it can be installed and starts without a
#     network: also manifest.webmanifest and sw.js (web/sw.js.in, ImluiWebPwa.cmake), which the page registers.
#     <background> (#rrggbb or empty) shows until the app draws.
#     Adds <target>_run, which serves the folder and opens it in the browser (Emscripten's emrun; Ctrl+C stops it).
include_guard(GLOBAL)

cmake_path(GET CMAKE_CURRENT_LIST_DIR PARENT_PATH _imlui_root)
set_property(GLOBAL PROPERTY IMLUI_WEB_DIR ${_imlui_root}/web)
set_property(GLOBAL PROPERTY IMLUI_WEB_PWA_SCRIPT ${CMAKE_CURRENT_LIST_DIR}/ImluiWebPwa.cmake)
unset(_imlui_root)

function(_imlui_setup_web_app target title icon pwa background)
    get_property(web_dir GLOBAL PROPERTY IMLUI_WEB_DIR)
    set(folder ${CMAKE_RUNTIME_OUTPUT_DIRECTORY})
    if(NOT folder)
        set(folder ${CMAKE_CURRENT_BINARY_DIR})
    endif()
    string(APPEND folder /${target})

    set(IMLUI_WEB_TITLE "${title}")
    string(REPLACE "&" "&amp;" IMLUI_WEB_TITLE "${IMLUI_WEB_TITLE}")
    string(REPLACE "<" "&lt;" IMLUI_WEB_TITLE "${IMLUI_WEB_TITLE}")
    set(IMLUI_WEB_MANIFEST "")
    if(pwa)
        set(IMLUI_WEB_MANIFEST "<link rel=\"manifest\" href=\"manifest.webmanifest\">")
    endif()
    set(IMLUI_WEB_BACKGROUND "color-scheme: light dark;")
    if(background)
        # The page's text ("Loading…") is dark on a light color and light on a dark one (Rec. 709 weights).
        string(SUBSTRING ${background} 1 2 red)
        string(SUBSTRING ${background} 3 2 green)
        string(SUBSTRING ${background} 5 2 blue)
        math(EXPR luma "(2126 * 0x${red} + 7152 * 0x${green} + 722 * 0x${blue}) / 10000")
        if(luma LESS 128)
            set(scheme dark)
        else()
            set(scheme light)
        endif()
        set(IMLUI_WEB_BACKGROUND "color-scheme: ${scheme}; background: ${background};")
    endif()
    set(generated ${CMAKE_CURRENT_BINARY_DIR}/imlui_app/${target})
    set(page ${generated}/index.html)
    configure_file(${web_dir}/index.html.in ${page} @ONLY)

    set_target_properties(${target} PROPERTIES
        OUTPUT_NAME index SUFFIX .html RUNTIME_OUTPUT_DIRECTORY ${folder} LINK_DEPENDS ${page})
    target_link_options(${target} PRIVATE "SHELL:--shell-file \"${page}\"")
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${icon} ${folder}/icon.png
        VERBATIM)
    if(pwa)
        _imlui_setup_pwa(${target} "${title}" ${icon} ${folder} ${generated} "${background}")
    else()
        # From a build with PWA: the page doesn't use them any more.
        file(REMOVE ${folder}/manifest.webmanifest ${folder}/sw.js)
    endif()
    add_custom_target(${target}_run
        COMMAND ${EMSCRIPTEN_ROOT_PATH}/emrun${EMCC_SUFFIX} --no-emrun-detect ${folder}/index.html
        DEPENDS ${target}
        USES_TERMINAL
        VERBATIM)
endfunction()

# The manifest and the service worker of <target>, in <folder>; <generated>: where the configured files go.
function(_imlui_setup_pwa target title icon folder generated background)
    get_property(web_dir GLOBAL PROPERTY IMLUI_WEB_DIR)
    get_property(script GLOBAL PROPERTY IMLUI_WEB_PWA_SCRIPT)

    # A PNG's size is in its header: two big-endian numbers from byte 16 on.
    file(READ ${icon} size OFFSET 16 LIMIT 8 HEX)
    string(SUBSTRING "${size}" 0 8 width)
    string(SUBSTRING "${size}" 8 8 height)
    math(EXPR width "0x${width}")
    math(EXPR height "0x${height}")
    if(NOT width EQUAL height OR width LESS 192)
        message(FATAL_ERROR "imlui_add_app(${target}): PWA needs a square ICON of 192 x 192 or more, and ${icon} is "
                            "${width} x ${height}")
    endif()
    set(IMLUI_WEB_ICON_SIZE ${width}x${height})
    string(REPLACE "\\" "\\\\" IMLUI_WEB_NAME "${title}")
    string(REPLACE "\"" "\\\"" IMLUI_WEB_NAME "${IMLUI_WEB_NAME}")
    set(IMLUI_WEB_COLORS "")
    if(background)
        set(IMLUI_WEB_COLORS "
  \"background_color\": \"${background}\",
  \"theme_color\": \"${background}\",")
    endif()
    set(manifest ${generated}/manifest.webmanifest)
    configure_file(${web_dir}/manifest.webmanifest.in ${manifest} @ONLY)

    set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS ${manifest} ${icon} ${web_dir}/sw.js.in ${script})
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${manifest} ${folder}/manifest.webmanifest
        COMMAND ${CMAKE_COMMAND} -DFOLDER=${folder} -DIN=${web_dir}/sw.js.in -DOUT=${folder}/sw.js -P ${script}
        VERBATIM)
endfunction()
