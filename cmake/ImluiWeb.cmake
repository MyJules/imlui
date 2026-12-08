# imlui_add_app's web part (cmake/ImluiAndroid.cmake calls it when Emscripten compiles). imlui's CMakeLists.txt includes
# this file; an installed package doesn't have it: a web build takes imlui as source.
#
#   _imlui_setup_web_app(<target> <title> <icon>)
#
#     <target> becomes a folder to publish as it is, <runtime output dir>/<target>/ (the runtime output dir:
#     CMAKE_RUNTIME_OUTPUT_DIRECTORY, else the current binary dir): index.html (web/index.html.in with <title>),
#     index.js, index.wasm and icon.png (<icon>, a PNG). Adds <target>_run, which serves the folder and opens it in the
#     browser (Emscripten's emrun; Ctrl+C stops it).
include_guard(GLOBAL)

cmake_path(GET CMAKE_CURRENT_LIST_DIR PARENT_PATH _imlui_root)
set_property(GLOBAL PROPERTY IMLUI_WEB_DIR ${_imlui_root}/web)
unset(_imlui_root)

function(_imlui_setup_web_app target title icon)
    get_property(web_dir GLOBAL PROPERTY IMLUI_WEB_DIR)
    set(folder ${CMAKE_RUNTIME_OUTPUT_DIRECTORY})
    if(NOT folder)
        set(folder ${CMAKE_CURRENT_BINARY_DIR})
    endif()
    string(APPEND folder /${target})

    set(IMLUI_WEB_TITLE "${title}")
    string(REPLACE "&" "&amp;" IMLUI_WEB_TITLE "${IMLUI_WEB_TITLE}")
    string(REPLACE "<" "&lt;" IMLUI_WEB_TITLE "${IMLUI_WEB_TITLE}")
    set(page ${CMAKE_CURRENT_BINARY_DIR}/imlui_app/${target}/index.html)
    configure_file(${web_dir}/index.html.in ${page} @ONLY)

    set_target_properties(${target} PROPERTIES
        OUTPUT_NAME index SUFFIX .html RUNTIME_OUTPUT_DIRECTORY ${folder} LINK_DEPENDS ${page})
    target_link_options(${target} PRIVATE "SHELL:--shell-file \"${page}\"")
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${icon} ${folder}/icon.png
        VERBATIM)
    add_custom_target(${target}_run
        COMMAND ${EMSCRIPTEN_ROOT_PATH}/emrun${EMCC_SUFFIX} --no-emrun-detect ${folder}/index.html
        DEPENDS ${target}
        USES_TERMINAL
        VERBATIM)
endfunction()
