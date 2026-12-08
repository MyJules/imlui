# CMake toolchain: WebAssembly with Emscripten (7.0 or later: the first checked whose libc++ ships the module `std`).
# It includes Emscripten's own toolchain file and adds what imlui needs:
#   - the libc++.modules.json CMake builds `import std` from. Emscripten's file forces the compiler's identification,
#     which is where CMake would look for it.
#   - native WebAssembly exceptions, for every target and the `std` module alike (Lua errors are C++ exceptions).
#
# Variables (on the first configure, -D<name>=... or the environment variable of the same name; cached):
#   EMSDK   the emsdk folder (holds upstream/emscripten)
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES EMSDK)
if(NOT EMSDK AND DEFINED ENV{EMSDK})
    set(EMSDK "$ENV{EMSDK}")
endif()
file(TO_CMAKE_PATH "${EMSDK}" EMSDK)
set(EMSDK "${EMSDK}" CACHE PATH "The emsdk folder" FORCE)

set(_imlui_emscripten "${EMSDK}/upstream/emscripten")
if(NOT EXISTS "${_imlui_emscripten}/cmake/Modules/Platform/Emscripten.cmake")
    message(FATAL_ERROR "imlui: EMSDK ('${EMSDK}') has no upstream/emscripten: set it to the emsdk folder "
                        "(`emsdk install latest`, `emsdk activate latest`)")
endif()

set(CMAKE_C_FLAGS_INIT "-fwasm-exceptions")
set(CMAKE_CXX_FLAGS_INIT "-fwasm-exceptions")
set(CMAKE_EXE_LINKER_FLAGS_INIT "-fwasm-exceptions")

include("${_imlui_emscripten}/cmake/Modules/Platform/Emscripten.cmake")

set(CMAKE_CXX_STDLIB_MODULES_JSON
    "${_imlui_emscripten}/cache/sysroot/lib/wasm32-emscripten/libc++.modules.json")
if(NOT EXISTS "${CMAKE_CXX_STDLIB_MODULES_JSON}")
    message(FATAL_ERROR "imlui: this Emscripten has no libc++.modules.json (${CMAKE_CXX_STDLIB_MODULES_JSON}), so "
                        "`import std` can't be built: install a newer one (7.0 or later)")
endif()

# C++ is compiled by Emscripten's clang itself, with the flags em++ would give it: em++ expands CMake's response file of
# module files (one -fmodule-file per module imported, directly or not) into clang's command line, which for a file that
# imports all of imlui passes Windows' limit of 32767 characters. clang reads the response file. em++ still links. So a
# target's compile options can't have em++'s own options (-s<SETTING>, --use-port): they go to the link options.
if(NOT _imlui_em_cflags)
    execute_process(COMMAND "${CMAKE_CXX_COMPILER}" -fwasm-exceptions --cflags
                    OUTPUT_VARIABLE _imlui_em_cflags OUTPUT_STRIP_TRAILING_WHITESPACE
                    RESULT_VARIABLE _imlui_em_result ERROR_VARIABLE _imlui_em_error)
    if(NOT _imlui_em_result EQUAL 0)
        message(FATAL_ERROR "imlui: em++ --cflags failed: ${_imlui_em_error}")
    endif()
    string(REPLACE "\\" "/" _imlui_em_cflags "${_imlui_em_cflags}")
    string(REPLACE "'" "\"" _imlui_em_cflags "${_imlui_em_cflags}")
endif()
set(CMAKE_CXX_COMPILE_OBJECT
    "\"${EMSDK}/upstream/bin/clang++${CMAKE_HOST_EXECUTABLE_SUFFIX}\" ${_imlui_em_cflags} <DEFINES> <INCLUDES> <FLAGS> -o <OBJECT> -c <SOURCE>")
