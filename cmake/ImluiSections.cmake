# A section per function and per variable, so the linker drops the code nothing reaches, not only the files nothing
# reaches. Without them clang puts each file's ordinary (non-inline) functions in one .text section on Windows, and one
# function used out of a file keeps the whole file and all it calls.
#
#   IMLUI_SECTION_COMPILE_OPTIONS  -ffunction-sections -fdata-sections, for C and C++: added to every target imlui
#                                  builds (its own and the vendored libraries; included before external/), and a
#                                  usage requirement of imlui_lua (src/CMakeLists.txt), so every target that links
#                                  imlui, the app's own included, is compiled with them too. Importing a module with
#                                  other flags than it was built with makes CMake build it again for the importer
#                                  (`<target>@synth` BMIs), and two `import std` BMIs then collide in one program.
#   IMLUI_SECTION_LINK_OPTIONS     what makes the linker drop them, outside Debug: lld-link /OPT:REF and /OPT:SAFEICF,
#                                  ld --gc-sections on Linux, and with lld (the compiler's default linker, or a target's
#                                  LINKER_TYPE LLD: CMAKE_LINKER_TYPE) --icf=safe too. A usage requirement of Dear
#                                  ImGui's target
#                                  (external/CMakeLists.txt), which every program links: the app's executable gets it,
#                                  from an installed package too.
#
# Both empty on Android, whose toolchain file passes the three already and safe folding too
# (cmake/toolchains/android-clang.cmake: -faddrsig, --icf=safe), and under Emscripten, where wasm-ld keeps only the
# functions it reaches by itself.
#
# Identical code folding: lld-link's default without /DEBUG is /OPT:REF,ICF, which folds every pair of identical
# functions and, once each variable has its own section, of identical constants, even where the program compares their
# addresses (a constant used as a Lua registry key, two C functions Lua tells apart). SAFEICF folds only what clang
# marks as not address-significant. Measured on imlui_smoke_host (clang-ship, Windows): no folding 8.73 MB, SAFEICF
# 8.23 MB, ICF 8.08 MB (docs/architecture.md#binary-size). ELF's lld has the same: --icf=safe, from the
# address-significance tables clang writes there by default on Linux (-faddrsig). GNU ld, Linux's default linker,
# folds nothing. The size probes' core on Linux (clang-linux-ship, stripped): GNU ld 6.59 MB, lld 6.56 MB, lld with
# --icf=safe 6.42 MB.
include_guard(GLOBAL)

set(IMLUI_SECTION_COMPILE_OPTIONS "")
set(IMLUI_SECTION_LINK_OPTIONS "")
if(NOT EMSCRIPTEN AND NOT ANDROID AND CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    set(IMLUI_SECTION_COMPILE_OPTIONS $<$<COMPILE_LANGUAGE:C,CXX>:-ffunction-sections$<SEMICOLON>-fdata-sections>)
    set(release $<NOT:$<CONFIG:Debug>>)
    if(CMAKE_CXX_COMPILER_LINKER_FRONTEND_VARIANT STREQUAL "MSVC" OR (WIN32 AND NOT MINGW))
        set(IMLUI_SECTION_LINK_OPTIONS $<${release}:LINKER:/OPT:REF> $<${release}:LINKER:/OPT:SAFEICF>)
    elseif(NOT APPLE)
        set(IMLUI_SECTION_LINK_OPTIONS $<${release}:LINKER:--gc-sections>)
        # Evaluated for the program being linked: its LINKER_TYPE.
        set(lld $<OR:$<STREQUAL:${CMAKE_CXX_COMPILER_LINKER_ID},LLD>,$<STREQUAL:$<TARGET_PROPERTY:LINKER_TYPE>,LLD>>)
        list(APPEND IMLUI_SECTION_LINK_OPTIONS $<$<AND:${release},${lld}>:LINKER:--icf=safe>)
        unset(lld)
    endif()
    unset(release)
    add_compile_options(${IMLUI_SECTION_COMPILE_OPTIONS})
endif()
