# Writes the service worker of an app made with PWA (ImluiWeb.cmake), run with cmake -P after each link: OUT is IN
# (web/sw.js.in) with the files in FOLDER and their hashes, and a version that changes with any of them.
cmake_minimum_required(VERSION 4.5)

set(lines "")
foreach(name index.html index.js index.wasm icon.png manifest.webmanifest)
    file(SHA256 ${FOLDER}/${name} hash)
    if(name STREQUAL "index.html")
        set(name ./) # some hosts redirect index.html to the folder, and a redirect can't be kept
    endif()
    list(APPEND lines "    '${name}': '${hash}',")
endforeach()
list(JOIN lines "\n" IMLUI_WEB_FILES)
file(SHA256 ${IN} template)
string(SHA256 IMLUI_WEB_VERSION "${template}${IMLUI_WEB_FILES}")
configure_file(${IN} ${OUT} @ONLY NEWLINE_STYLE LF)
