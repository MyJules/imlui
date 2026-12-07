# Link-time optimization: clang's ThinLTO over imlui, Lua, Dear ImGui and the app, which inlines calls between them.
#
#   IMLUI_LTO  OFF by default, as it makes builds slower: -DIMLUI_LTO=ON for a Release build where the faster frames are
#              worth it. Tried on Windows only. Not for an imlui you install: its static libraries would hold bitcode
#              that only the same clang reads.
#
# Included before external/, so the flags reach the vendored libraries. They are usage requirements of the library too
# (src/CMakeLists.txt), so the app's own code takes part.
include_guard(GLOBAL)

option(IMLUI_LTO "Link-time optimization (ThinLTO) of imlui, its vendored libraries and the targets that link it" OFF)

if(IMLUI_LTO)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR "IMLUI_LTO needs clang")
    endif()
    set(IMLUI_LTO_COMPILE_OPTIONS $<$<COMPILE_LANGUAGE:C,CXX>:-flto=thin>)
    set(IMLUI_LTO_LINK_OPTIONS -flto=thin -fuse-ld=lld)
    add_compile_options(${IMLUI_LTO_COMPILE_OPTIONS})
    add_link_options(${IMLUI_LTO_LINK_OPTIONS})
endif()
