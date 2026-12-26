# The test shaders.current (tests/CMakeLists.txt): every shader's compiled module (imlui_add_shader,
# cmake/ImluiShaders.cmake) was made from its source as it is now, by the digest in the module's first line. Needs no
# shader compiler; what the compilers give is imlui_shaders_check's.
#
#   cmake "-DSHADERS=<source>|<module>;..." -DMODULES=<folder> -DROOT=<imlui's folder> -P shaders_current.cmake
include(${ROOT}/cmake/ImluiCompileShader.cmake)
set(stale "")
foreach(shader IN LISTS SHADERS)
    string(REPLACE "|" ";" shader "${shader}")
    list(GET shader 0 source)
    list(GET shader 1 module)
    shader_digest(digest "${source}" "${MODULES}")
    file(STRINGS "${module}" first LIMIT_COUNT 1)
    if(NOT first MATCHES ": ${digest}$")
        string(APPEND stale "\n  ${module}\n    isn't made from ${source} as it is now")
    endif()
endforeach()
if(NOT SHADERS OR stale)
    message(FATAL_ERROR "Build the target imlui_shaders (docs/development.md, \"Shaders\"):${stale}")
endif()
