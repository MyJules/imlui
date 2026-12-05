# A cache of configure-check results shared between build folders, as SDL's own SDL_PRESEED does for MSVC and
# Emscripten (external/SDL/cmake/Preseed*Cache.cmake), but recorded from a real configure instead of written by hand.
#
#   imlui_check_cache_begin(<name>)   before the code whose checks are cached (add_subdirectory(SDL))
#   imlui_check_cache_end(<name>)     after it
#
# A configure check (check_include_file, check_symbol_exists, check_c_source_compiles, check_c_compiler_flag, ...) is
# a try_compile: on Windows about 1.3 s each with clang, and SDL runs about 170 of them, so a new build folder spent
# about 4 minutes on them. Their results are cache entries (INTERNAL, help text "Have symbol ...", "Have include
# ...", "Have library ...", "Test ..."), and a check whose variable is already defined doesn't run. So _end writes the
# results the checks between the two calls produced to <dir>/<name>-<key>.cmake, and _begin of a later configure, in
# any build folder, of any app, sets them first.
#
# A re-configure of a build folder that already has them skips all this (its own cache holds the results).
#
# <key> is a hash of everything a result depends on: the compilers (path, id, version, target), the sysroot, the
# system and processor, the API level, the flags (CMAKE_<LANG>_FLAGS and the build type's, the linker's, the MSVC
# runtime), the headers the compiler searches (`<cc> -E -v`: the Visual Studio, Windows SDK or NDK versions), the
# SDL_* cache values set before the call and the files of the checked code (<dir>/CMakeLists.txt and cmake/*.cmake
# under the source folder given to _begin). Anything else changing is the user's to clear: delete the folder.
#
#   IMLUI_CHECK_CACHE      ON (default) or OFF: no reading, no writing
#   IMLUI_CHECK_CACHE_DIR  the folder (default: %LOCALAPPDATA%/imlui/check-cache on Windows,
#                          $XDG_CACHE_HOME/imlui/check-cache or ~/.cache/imlui/check-cache elsewhere)
include_guard(GLOBAL)

option(IMLUI_CHECK_CACHE "Share configure-check results (SDL's) between build folders" ON)

function(_imlui_check_cache_dir out)
    if(IMLUI_CHECK_CACHE_DIR)
        set(dir "${IMLUI_CHECK_CACHE_DIR}")
    elseif(CMAKE_HOST_WIN32 AND DEFINED ENV{LOCALAPPDATA})
        set(dir "$ENV{LOCALAPPDATA}/imlui/check-cache")
    elseif(DEFINED ENV{XDG_CACHE_HOME} AND NOT "$ENV{XDG_CACHE_HOME}" STREQUAL "")
        set(dir "$ENV{XDG_CACHE_HOME}/imlui/check-cache")
    elseif(DEFINED ENV{HOME})
        set(dir "$ENV{HOME}/.cache/imlui/check-cache")
    else()
        set(dir "")
    endif()
    file(TO_CMAKE_PATH "${dir}" dir)
    set(${out} "${dir}" PARENT_SCOPE)
endfunction()

# The INTERNAL cache entries that are configure-check results.
function(_imlui_check_cache_results out)
    get_property(names GLOBAL PROPERTY CACHE_VARIABLES)
    set(results "")
    foreach(name IN LISTS names)
        get_property(type CACHE ${name} PROPERTY TYPE)
        if(type STREQUAL "INTERNAL")
            get_property(help CACHE ${name} PROPERTY HELPSTRING)
            if(help MATCHES "^(Have (symbol|include|includes|library|function|variable) |Test )")
                list(APPEND results ${name})
            endif()
        endif()
    endforeach()
    set(${out} "${results}" PARENT_SCOPE)
endfunction()

# <out>: the cache file for this toolchain and the code under <source_dir>.
function(_imlui_check_cache_file out name source_dir)
    _imlui_check_cache_dir(dir)
    if(NOT dir)
        set(${out} "" PARENT_SCOPE)
        return()
    endif()
    set(key "format=1")
    foreach(var CMAKE_SYSTEM_NAME CMAKE_SYSTEM_PROCESSOR CMAKE_SYSROOT CMAKE_OSX_SYSROOT CMAKE_OSX_DEPLOYMENT_TARGET
                ANDROID_NATIVE_API_LEVEL CMAKE_BUILD_TYPE CMAKE_TRY_COMPILE_CONFIGURATION CMAKE_MSVC_RUNTIME_LIBRARY
                CMAKE_EXE_LINKER_FLAGS CMAKE_SHARED_LINKER_FLAGS IMLUI_SANITIZERS)
        string(APPEND key "\n${var}=${${var}}")
    endforeach()
    string(TOUPPER "${CMAKE_BUILD_TYPE}" config)
    get_property(languages GLOBAL PROPERTY ENABLED_LANGUAGES)
    list(SORT languages)
    foreach(lang IN LISTS languages)
        foreach(suffix COMPILER COMPILER_ID COMPILER_VERSION COMPILER_TARGET FLAGS FLAGS_${config})
            string(APPEND key "\nCMAKE_${lang}_${suffix}=${CMAKE_${lang}_${suffix}}")
        endforeach()
    endforeach()
    # The headers the C compiler searches: which Visual Studio, Windows SDK, NDK or system headers the checks see.
    if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU" AND NOT CMAKE_C_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
        set(args -E -v -x c)
        if(CMAKE_C_COMPILER_TARGET)
            list(APPEND args --target=${CMAKE_C_COMPILER_TARGET})
        endif()
        if(CMAKE_SYSROOT)
            list(APPEND args --sysroot=${CMAKE_SYSROOT})
        endif()
        separate_arguments(flags NATIVE_COMMAND "${CMAKE_C_FLAGS}")
        if(CMAKE_HOST_WIN32)
            set(null NUL)
        else()
            set(null /dev/null)
        endif()
        execute_process(COMMAND ${CMAKE_C_COMPILER} ${args} ${flags} ${null} OUTPUT_QUIET ERROR_VARIABLE verbose
                        RESULT_VARIABLE result)
        if(result EQUAL 0 AND verbose MATCHES "#include <...> search starts here:(.*)End of search list")
            string(APPEND key "\nsearch=${CMAKE_MATCH_1}")
        else()
            string(APPEND key "\nsearch=?${result}")
        endif()
    endif()
    # The options the checked code was given.
    get_property(names GLOBAL PROPERTY CACHE_VARIABLES)
    list(SORT names)
    foreach(var IN LISTS names)
        if(var MATCHES "^SDL_")
            get_property(type CACHE ${var} PROPERTY TYPE)
            if(NOT type STREQUAL "INTERNAL")
                string(APPEND key "\n${var}=${${var}}")
            endif()
        endif()
    endforeach()
    # The checked code itself.
    file(GLOB files ${source_dir}/CMakeLists.txt ${source_dir}/cmake/*.cmake)
    list(SORT files)
    foreach(file IN LISTS files)
        file(SHA256 ${file} hash)
        cmake_path(RELATIVE_PATH file BASE_DIRECTORY ${source_dir})
        string(APPEND key "\n${file}=${hash}")
    endforeach()
    string(SHA256 hash "${key}")
    string(SUBSTRING ${hash} 0 16 hash)
    set(${out} "${dir}/${name}-${hash}.cmake" PARENT_SCOPE)
endfunction()

# Leaves _imlui_check_cache_{file,before,seeded}_<name> in the caller's scope, for imlui_check_cache_end there. The
# results it loads are cache entries, which need no passing back.
function(imlui_check_cache_begin name source_dir)
    set(file "")
    set(before "")
    set(seeded "")
    # A build folder that has the results already (a re-configure) needs nothing: its own cache holds them. Its SDL_*
    # options are all in the cache by then, so the key would differ from the fresh configure's anyway.
    if(IMLUI_CHECK_CACHE AND NOT DEFINED CACHE{_IMLUI_CHECK_CACHE_DONE_${name}})
        _imlui_check_cache_file(file ${name} ${source_dir})
        _imlui_check_cache_results(before)
        if(file AND EXISTS "${file}")
            include("${file}")
            _imlui_check_cache_results(seeded)
            if(before)
                list(REMOVE_ITEM seeded ${before})
            endif()
            message(STATUS "imlui: ${name}'s configure checks from ${file}")
        endif()
    endif()
    set(_imlui_check_cache_file_${name} "${file}" PARENT_SCOPE)
    set(_imlui_check_cache_before_${name} "${before}" PARENT_SCOPE)
    set(_imlui_check_cache_seeded_${name} "${seeded}" PARENT_SCOPE)
endfunction()

function(imlui_check_cache_end name)
    set(file "${_imlui_check_cache_file_${name}}")
    if(NOT IMLUI_CHECK_CACHE OR NOT file)
        return()
    endif()
    set(_IMLUI_CHECK_CACHE_DONE_${name} "${file}" CACHE INTERNAL
        "imlui_check_cache: this build folder has ${name}'s results")
    _imlui_check_cache_results(after)
    set(new ${after})
    if(_imlui_check_cache_before_${name})
        list(REMOVE_ITEM new ${_imlui_check_cache_before_${name}})
    endif()
    # Nothing to write unless a check ran: every result came from the file already.
    set(fresh ${new})
    if(_imlui_check_cache_seeded_${name})
        list(REMOVE_ITEM fresh ${_imlui_check_cache_seeded_${name}})
    endif()
    if(NOT fresh)
        return()
    endif()
    list(SORT new)
    set(content "# Configure-check results of ${name}, written by imlui (cmake/ImluiCheckCache.cmake). ")
    string(APPEND content "Safe to delete.\n")
    foreach(var IN LISTS new)
        get_property(help CACHE ${var} PROPERTY HELPSTRING)
        string(REPLACE "\\" "\\\\" value "${${var}}")
        string(REPLACE "\"" "\\\"" value "${value}")
        string(REPLACE "\\" "\\\\" help "${help}")
        string(REPLACE "\"" "\\\"" help "${help}")
        string(APPEND content "if(NOT DEFINED ${var})\n"
                              "  set(${var} \"${value}\" CACHE INTERNAL \"${help}\")\n"
                              "endif()\n")
    endforeach()
    # Written next to it and renamed: configures running at the same time never read half a file.
    cmake_path(GET file PARENT_PATH dir)
    string(RANDOM LENGTH 8 tag)
    file(MAKE_DIRECTORY "${dir}")
    file(WRITE "${file}.${tag}.tmp" "${content}")
    file(RENAME "${file}.${tag}.tmp" "${file}" RESULT error)
    if(error)
        file(REMOVE "${file}.${tag}.tmp")
    else()
        list(LENGTH new count)
        message(STATUS "imlui: ${name}'s ${count} configure-check results saved to ${file}")
    endif()
endfunction()
