# Warning policy and debug hardening for imlui's own targets (imlui, the tools, the tests), and for an app's targets:
# an app that adds imlui as a subproject calls these on its own targets too.
# Vendored code in external/ is never passed through here; it keeps its own flags.
# See CODE_STYLE.md, "Warnings and compiler checks".
include_guard(GLOBAL)

# imlui_set_warnings(<target>)
#   Zero tolerance: every warning is an error, through COMPILE_WARNING_AS_ERROR alone (no literal -Werror, which
#   `cmake --compile-no-warning-as-error` couldn't take back). Third-party headers reach our targets as SYSTEM
#   includes (external/CMakeLists.txt), so these flags only judge our code. The flags are $<BUILD_INTERFACE:...>: an
#   installed imlui exports its modules' compile options, and an app that imports them rebuilds their BMIs with its
#   own compiler, which mustn't fail on a warning a newer clang adds.
function(imlui_set_warnings target)
    set_target_properties(${target} PROPERTIES COMPILE_WARNING_AS_ERROR ON)
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        if(CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
            # clang-cl reads -Wall as cl's /Wall, which is clang's -Weverything, and has no -Wextra. Its /W4 is
            # clang's -Wall -Wextra; the other -W flags below are clang's own, which clang-cl takes as they are.
            set(flags /W4)
        else()
            set(flags -Wall -Wextra)
        endif()
        list(APPEND flags
            -Wpedantic
            -Wshadow
            -Wconversion -Wsign-conversion
            -Wold-style-cast
            -Wcast-align
            -Wnon-virtual-dtor
            -Woverloaded-virtual
            -Wnull-dereference
            -Wdouble-promotion
            -Wformat=2
            -Wimplicit-fallthrough
            -Wunused
            -Wextra-semi
            -Wmissing-declarations
            # CMake compiles the module `std` with the compile options of the target that imports it, these
            # included, and the MSVC STL's std.ixx #includes its headers in the module purview: 57 of these
            # warnings, errors here. CMake adds -Wno-reserved-module-identifier for `std`, not this, and there's no
            # way to give the std BMI options of its own. Our modules include in the global module fragment only
            # (CODE_STYLE.md), so we give up the warning for them too. (The dependency scan of std.ixx still prints
            # them as warnings: clang-scan-deps ignores -Wno-... flags.)
            -Wno-include-angled-in-module-purview
        )
        target_compile_options(${target} PRIVATE "$<BUILD_INTERFACE:${flags}>")
    endif()
endfunction()

# imlui_set_hardening(<target>)
#   Debug only: trap on signed integer overflow. The MSVC STL's checked iterators are already on in
#   Debug (/MDd selects _ITERATOR_DEBUG_LEVEL=2), so nothing is added for them. Not for vendored Lua,
#   which relies on wrapping integer arithmetic. A module's BMI records the setting and clang refuses to import one
#   built differently, so the imlui library passes it on to whatever links it (src/CMakeLists.txt): an app's targets
#   that import imlui get it in Debug whether they call this or not.
function(imlui_set_hardening target)
    imlui_trapv_flag(trapv)
    if(trapv)
        target_compile_options(${target} PRIVATE $<$<CONFIG:Debug>:${trapv}>)
    endif()
endfunction()

# imlui_trapv_flag(<out-var>)
#   The flag imlui_set_hardening adds in Debug, spelled for the compiler's command line: -ftrapv, or /clang:-ftrapv for
#   clang-cl (which doesn't take -ftrapv itself). Empty when the compiler isn't clang.
function(imlui_trapv_flag out)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        set(${out} "" PARENT_SCOPE)
    elseif(CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
        set(${out} /clang:-ftrapv PARENT_SCOPE)
    else()
        set(${out} -ftrapv PARENT_SCOPE)
    endif()
endfunction()
