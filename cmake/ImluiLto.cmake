# Link-time optimization: clang's ThinLTO over imlui, Lua, Dear ImGui and the app, which inlines calls between them.
#
#   IMLUI_LTO  ON by default only for an app's build to ship on Windows: imlui added as source, CMAKE_BUILD_TYPE
#              Release and IMLUI_DEV_PATHS=OFF. Elsewhere it is OFF: other systems are untested, dev builds would link
#              slower, and an installed imlui's static libraries would hold bitcode that only the same clang reads.
#
# Included after ImluiResources (IMLUI_DEV_PATHS) and before external/, so the flags reach the vendored libraries. They
# are usage requirements of the library too (src/CMakeLists.txt), so the app's own code takes part.
include_guard(GLOBAL)

set(_imlui_lto_default OFF)
if(WIN32 AND NOT PROJECT_IS_TOP_LEVEL AND NOT IMLUI_DEV_PATHS AND NOT IMLUI_INSTALL AND NOT IMLUI_SANITIZERS
   AND NOT IMLUI_FUZZ AND CMAKE_BUILD_TYPE STREQUAL "Release" AND CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    set(_imlui_lto_default ON)
endif()
option(IMLUI_LTO "Link-time optimization (ThinLTO) of imlui, its vendored libraries and the targets that link it"
       ${_imlui_lto_default})
unset(_imlui_lto_default)

if(IMLUI_LTO)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR "IMLUI_LTO needs clang")
    endif()
    set(IMLUI_LTO_COMPILE_OPTIONS $<$<COMPILE_LANGUAGE:C,CXX>:-flto=thin>)
    set(IMLUI_LTO_LINK_OPTIONS -flto=thin -fuse-ld=lld)
    add_compile_options(${IMLUI_LTO_COMPILE_OPTIONS})
    add_link_options(${IMLUI_LTO_LINK_OPTIONS})
endif()
