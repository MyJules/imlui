# CMake toolchain: a host clang cross-compiling for Android against the NDK's sysroot, with a static libc++ built
# from the same LLVM release as the host clang (tools/android/build-toolchain.sh), so `import std;` works. The NDK's
# own libc++ ships no module sources and its clang is older than the one imlui needs.
#
# Variables (on the first configure, -D<name>=... or the environment variable of the same name; all cached):
#   IMLUI_ANDROID_ROOT    the folder build-toolchain.sh's ROOT installed into. The two below are found in it:
#                         the libc++ at <root>/toolchain/llvm-<host clang version>-android, and the NDK that libc++ was
#                         built with (named in its imlui-toolchain.txt; for an install without that file, the newest
#                         <root>/ndk/* with a sysroot). imlui_add_app (cmake/ImluiAndroid.cmake) finds <root>/sdk and
#                         <root>/jdk in it too.
#   IMLUI_ANDROID_LIBCXX  instead of, or over, the root: the folder build-toolchain.sh installed,
#                         <root>/toolchain/llvm-<version>-android (holds clang-resource/ and one folder per ABI)
#   ANDROID_NDK           instead of, or over, the root: the NDK root (its sysroot is used; ANDROID_NDK_ROOT and
#                         ANDROID_NDK_HOME work too)
#   ANDROID_ABI           arm64-v8a (default) or x86_64
#   ANDROID_PLATFORM      minimum API level, 29 by default ("android-29" works too)
#
# The host clang (clang/clang++ on PATH, or CMAKE_C_COMPILER/CMAKE_CXX_COMPILER) must be the version the libc++ was
# built from: the configure stops when it isn't (the version in the libc++'s imlui-toolchain.txt, else in its folder's
# name).
# The variables reach try_compile() projects too.
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES ANDROID_ABI ANDROID_PLATFORM ANDROID_NDK IMLUI_ANDROID_LIBCXX)

foreach(_imlui_var IN ITEMS IMLUI_ANDROID_ROOT IMLUI_ANDROID_LIBCXX ANDROID_NDK ANDROID_ABI ANDROID_PLATFORM)
    if(NOT ${_imlui_var} AND DEFINED ENV{${_imlui_var}} AND NOT "$ENV{${_imlui_var}}" STREQUAL "")
        set(${_imlui_var} "$ENV{${_imlui_var}}")
    endif()
endforeach()
if(NOT ANDROID_NDK)
    if(DEFINED ENV{ANDROID_NDK_ROOT})
        set(ANDROID_NDK "$ENV{ANDROID_NDK_ROOT}")
    elseif(DEFINED ENV{ANDROID_NDK_HOME})
        set(ANDROID_NDK "$ENV{ANDROID_NDK_HOME}")
    endif()
endif()

# Given folders are cached, so a later re-configure (a CMakeLists.txt changed) doesn't need the environment any more.
# Folders found in the root are not: the root is cached, and they are found again on each configure. (This file runs
# more than once per configure; _imlui_*_from_root mark what an earlier run found.)
foreach(_imlui_var IN ITEMS libcxx ndk)
    if(_imlui_var STREQUAL "libcxx")
        set(_imlui_name IMLUI_ANDROID_LIBCXX)
    else()
        set(_imlui_name ANDROID_NDK)
    endif()
    if(_imlui_${_imlui_var}_from_root)
        set(${_imlui_name} "")
    endif()
    set(_imlui_${_imlui_var}_given "${${_imlui_name}}")
endforeach()

# The host clang's version, from `clang++ --version` (cheap, and works before project()). try_compile() projects
# get the folders from the outer project and skip this.
get_property(_imlui_in_try_compile GLOBAL PROPERTY IN_TRY_COMPILE)
if(NOT _imlui_in_try_compile)
    if(CMAKE_CXX_COMPILER)
        set(_imlui_clang "${CMAKE_CXX_COMPILER}")
    else()
        set(_imlui_clang clang++)
    endif()
    if(NOT IS_ABSOLUTE "${_imlui_clang}")
        find_program(_imlui_clang_path NAMES "${_imlui_clang}" NO_CACHE NO_CMAKE_FIND_ROOT_PATH)
        if(_imlui_clang_path)
            set(_imlui_clang "${_imlui_clang_path}")
        endif()
    endif()
    execute_process(COMMAND "${_imlui_clang}" --version OUTPUT_VARIABLE _imlui_clang_out ERROR_QUIET
                    RESULT_VARIABLE _imlui_clang_result)
    if(NOT _imlui_clang_result EQUAL 0 OR NOT _imlui_clang_out MATCHES "clang version ([0-9]+\\.[0-9]+\\.[0-9]+)")
        message(FATAL_ERROR "android-clang: can't run the host clang '${_imlui_clang}' for its version "
                            "(put clang++ on PATH, or set CMAKE_CXX_COMPILER)")
    endif()
    set(_imlui_clang_version "${CMAKE_MATCH_1}")

    if(IMLUI_ANDROID_ROOT)
        file(TO_CMAKE_PATH "${IMLUI_ANDROID_ROOT}" IMLUI_ANDROID_ROOT)
        set(IMLUI_ANDROID_ROOT "${IMLUI_ANDROID_ROOT}" CACHE PATH
            "The folder tools/android/build-toolchain.sh installed into (ndk/, toolchain/, sdk/, jdk/)" FORCE)
        if(NOT IS_DIRECTORY "${IMLUI_ANDROID_ROOT}")
            message(FATAL_ERROR "android-clang: IMLUI_ANDROID_ROOT=${IMLUI_ANDROID_ROOT} is not a folder")
        endif()
    endif()

    # The libc++: given, else the root's for this clang (so after a clang upgrade and a re-run of build-toolchain.sh
    # the next configure takes the new one).
    if(NOT IMLUI_ANDROID_LIBCXX AND IMLUI_ANDROID_ROOT)
        set(IMLUI_ANDROID_LIBCXX "${IMLUI_ANDROID_ROOT}/toolchain/llvm-${_imlui_clang_version}-android")
        set(_imlui_libcxx_from_root TRUE)
        if(NOT IS_DIRECTORY "${IMLUI_ANDROID_LIBCXX}")
            file(GLOB _imlui_found LIST_DIRECTORIES true RELATIVE "${IMLUI_ANDROID_ROOT}/toolchain"
                 "${IMLUI_ANDROID_ROOT}/toolchain/llvm-*-android")
            if(_imlui_found)
                list(JOIN _imlui_found ", " _imlui_found)
                set(_imlui_found "it has ${_imlui_found}")
            else()
                set(_imlui_found "it has none")
            endif()
            message(FATAL_ERROR "android-clang: no libc++ for the host clang ${_imlui_clang_version} "
                                "(${_imlui_clang}) in ${IMLUI_ANDROID_ROOT}/toolchain (${_imlui_found}). The libc++ "
                                "must come from the host clang's LLVM release: run tools/android/build-toolchain.sh "
                                "again with ROOT=${IMLUI_ANDROID_ROOT}, or use the clang it was built for (PATH or "
                                "CMAKE_CXX_COMPILER).")
        endif()
    endif()
    if(NOT IMLUI_ANDROID_LIBCXX)
        message(FATAL_ERROR "android-clang: set IMLUI_ANDROID_ROOT (-D or environment) to the folder "
                            "tools/android/build-toolchain.sh installed into (its ROOT), or IMLUI_ANDROID_LIBCXX and "
                            "ANDROID_NDK to the libc++ and NDK folders")
    endif()
    file(TO_CMAKE_PATH "${IMLUI_ANDROID_LIBCXX}" IMLUI_ANDROID_LIBCXX)

    # What the libc++ was built from: build-toolchain.sh writes imlui-toolchain.txt (llvm=<version>, ndk=<folder
    # name>); an older install has only the folder's name.
    set(_imlui_libcxx_version "")
    set(_imlui_libcxx_ndk "")
    if(EXISTS "${IMLUI_ANDROID_LIBCXX}/imlui-toolchain.txt")
        file(STRINGS "${IMLUI_ANDROID_LIBCXX}/imlui-toolchain.txt" _imlui_lines)
        foreach(_imlui_line IN LISTS _imlui_lines)
            if(_imlui_line MATCHES "^llvm=(.+)$")
                set(_imlui_libcxx_version "${CMAKE_MATCH_1}")
            elseif(_imlui_line MATCHES "^ndk=(.+)$")
                set(_imlui_libcxx_ndk "${CMAKE_MATCH_1}")
            endif()
        endforeach()
    endif()
    if(NOT _imlui_libcxx_version)
        cmake_path(GET IMLUI_ANDROID_LIBCXX FILENAME _imlui_name)
        if(_imlui_name MATCHES "^llvm-([0-9]+\\.[0-9]+\\.[0-9]+)-android$")
            set(_imlui_libcxx_version "${CMAKE_MATCH_1}")
        endif()
    endif()
    if(_imlui_libcxx_version AND NOT _imlui_libcxx_version STREQUAL _imlui_clang_version)
        set(_imlui_also "")
        if(_imlui_libcxx_given)
            set(_imlui_also " (then set IMLUI_ANDROID_LIBCXX to its new folder, or IMLUI_ANDROID_ROOT instead)")
        endif()
        message(FATAL_ERROR "android-clang: the host clang is ${_imlui_clang_version} (${_imlui_clang}), but the "
                            "libc++ in ${IMLUI_ANDROID_LIBCXX} was built for clang ${_imlui_libcxx_version}. "
                            "`import std` needs both from the same LLVM release: run tools/android/build-toolchain.sh "
                            "again, which builds the libc++ for the clang on PATH${_imlui_also}, or use clang "
                            "${_imlui_libcxx_version}.")
    endif()

    # The NDK: given, else the root's: the one the libc++ was built with, else the newest with a sysroot (by its
    # source.properties' Pkg.Revision).
    if(NOT ANDROID_NDK AND IMLUI_ANDROID_ROOT)
        if(_imlui_libcxx_ndk AND IS_DIRECTORY "${IMLUI_ANDROID_ROOT}/ndk/${_imlui_libcxx_ndk}")
            set(ANDROID_NDK "${IMLUI_ANDROID_ROOT}/ndk/${_imlui_libcxx_ndk}")
        else()
            file(GLOB _imlui_ndks LIST_DIRECTORIES true "${IMLUI_ANDROID_ROOT}/ndk/*")
            set(_imlui_best "")
            foreach(_imlui_ndk IN LISTS _imlui_ndks)
                file(GLOB _imlui_sysroot
                     "${_imlui_ndk}/toolchains/llvm/prebuilt/*/sysroot/usr/include/android/api-level.h")
                if(_imlui_sysroot AND EXISTS "${_imlui_ndk}/source.properties")
                    file(STRINGS "${_imlui_ndk}/source.properties" _imlui_rev REGEX "^Pkg\\.Revision *=")
                    string(REGEX REPLACE "^Pkg\\.Revision *= *([0-9.]+).*$" "\\1" _imlui_rev "${_imlui_rev}")
                    if(NOT _imlui_best OR _imlui_rev VERSION_GREATER _imlui_best_rev)
                        set(_imlui_best "${_imlui_ndk}")
                        set(_imlui_best_rev "${_imlui_rev}")
                    endif()
                endif()
            endforeach()
            set(ANDROID_NDK "${_imlui_best}")
        endif()
        set(_imlui_ndk_from_root TRUE)
        if(NOT ANDROID_NDK)
            message(FATAL_ERROR "android-clang: no NDK in ${IMLUI_ANDROID_ROOT}/ndk (run "
                                "tools/android/build-toolchain.sh with ROOT=${IMLUI_ANDROID_ROOT}, or set ANDROID_NDK)")
        endif()
    endif()
    if(NOT ANDROID_NDK)
        message(FATAL_ERROR "android-clang: set ANDROID_NDK (-D or environment; ANDROID_NDK_ROOT works too) to the NDK "
                            "root, or IMLUI_ANDROID_ROOT")
    endif()
endif()
file(TO_CMAKE_PATH "${IMLUI_ANDROID_LIBCXX}" IMLUI_ANDROID_LIBCXX)
file(TO_CMAKE_PATH "${ANDROID_NDK}" ANDROID_NDK)
if(_imlui_libcxx_given)
    set(IMLUI_ANDROID_LIBCXX "${IMLUI_ANDROID_LIBCXX}" CACHE PATH "libc++ for Android built by build-toolchain.sh"
        FORCE)
endif()
if(_imlui_ndk_given)
    set(ANDROID_NDK "${ANDROID_NDK}" CACHE PATH "Android NDK root" FORCE)
endif()
if(NOT ANDROID_ABI)
    set(ANDROID_ABI arm64-v8a)
endif()
if(NOT ANDROID_PLATFORM)
    set(ANDROID_PLATFORM 29)
endif()
string(REGEX REPLACE "^android-" "" _imlui_android_api "${ANDROID_PLATFORM}")

if(ANDROID_ABI STREQUAL "arm64-v8a")
    set(_imlui_android_arch aarch64)
elseif(ANDROID_ABI STREQUAL "x86_64")
    set(_imlui_android_arch x86_64)
else()
    message(FATAL_ERROR "android-clang: unsupported ANDROID_ABI '${ANDROID_ABI}' (arm64-v8a or x86_64)")
endif()

if(CMAKE_HOST_WIN32)
    set(_imlui_ndk_host windows-x86_64)
elseif(CMAKE_HOST_APPLE)
    set(_imlui_ndk_host darwin-x86_64)
else()
    set(_imlui_ndk_host linux-x86_64)
endif()
set(_imlui_android_sysroot "${ANDROID_NDK}/toolchains/llvm/prebuilt/${_imlui_ndk_host}/sysroot")
set(_imlui_android_stl "${IMLUI_ANDROID_LIBCXX}/${ANDROID_ABI}")
set(_imlui_android_res "${IMLUI_ANDROID_LIBCXX}/clang-resource")
if(NOT EXISTS "${_imlui_android_sysroot}/usr/include/android/api-level.h")
    message(FATAL_ERROR "android-clang: no NDK sysroot at ${_imlui_android_sysroot} (ANDROID_NDK=${ANDROID_NDK})")
endif()
if(NOT EXISTS "${_imlui_android_stl}/lib/libc++.modules.json")
    message(FATAL_ERROR "android-clang: no libc++ for ${ANDROID_ABI} in ${IMLUI_ANDROID_LIBCXX} "
                        "(run tools/android/build-toolchain.sh with that ABI)")
endif()

# CMAKE_SYSTEM_VERSION=1 keeps CMake's built-in NDK support out of the way (as llvm-project/runtimes/cmake/android
# does); CMake still sets ANDROID.
set(CMAKE_SYSTEM_NAME Android)
set(CMAKE_SYSTEM_VERSION 1)
set(CMAKE_SYSTEM_PROCESSOR ${_imlui_android_arch})
set(ANDROID TRUE)
set(ANDROID_NATIVE_API_LEVEL ${_imlui_android_api})

if(NOT CMAKE_C_COMPILER)
    set(CMAKE_C_COMPILER clang)
endif()
if(NOT CMAKE_CXX_COMPILER)
    set(CMAKE_CXX_COMPILER clang++)
endif()
set(_imlui_android_triple "${_imlui_android_arch}-linux-android${_imlui_android_api}")
set(CMAKE_C_COMPILER_TARGET   ${_imlui_android_triple})
set(CMAKE_CXX_COMPILER_TARGET ${_imlui_android_triple})
set(CMAKE_ASM_COMPILER_TARGET ${_imlui_android_triple})
set(CMAKE_SYSROOT "${_imlui_android_sysroot}")

# The resource dir is the host clang's headers plus the NDK's Android builtins and libunwind (build-toolchain.sh
# copies them together). Our libc++ headers replace the NDK's (-stdlib++-isystem); libc++.a (libc++abi merged in)
# is linked statically, and --exclude-libs keeps it hidden inside each shared library: the runtime's archives only, not
# ALL, which would also hide what other static libraries export on purpose (SDL's JNI_OnLoad, which the Java side
# needs to find in libmain.so). --as-needed: only the system
# libraries a symbol is taken from are NEEDED (SDL asks for EGL, which it loads at run time).
# No -D_FORTIFY_SOURCE, and __BIONIC_CTYPE_INLINE=inline: Bionic's fortify wrappers and ctype functions are
# `static inline`, and the std module can't export functions with internal linkage ("using declaration referring
# to 'sprintf' with internal linkage cannot be exported").
# A section per function and per variable, and --gc-sections, so the linker drops what nothing reaches; and safe
# identical code folding (--icf=safe), as lld-link's /OPT:SAFEICF on Windows (cmake/ImluiSections.cmake): it folds
# only what the compiler marked as not address-significant, so a constant used as a Lua registry key or two C
# functions Lua tells apart stay apart. That mark is the .llvm_addrsig section, which clang writes for ELF only with
# -faddrsig (not by default here): without it --icf=safe folds nothing. On the size probes' core libmain.so (stripped,
# arm64-v8a) 6,394,840 -> 6,268,184 bytes (-124 KB, -2%), with every feature -152 KB.
set(_imlui_android_common
    -resource-dir=${_imlui_android_res} -fPIC -ffunction-sections -fdata-sections -faddrsig -funwind-tables
    -fstack-protector-strong)
list(JOIN _imlui_android_common " " _imlui_android_common)
set(CMAKE_C_FLAGS_INIT   "${_imlui_android_common}")
set(CMAKE_CXX_FLAGS_INIT
    "${_imlui_android_common} -D__BIONIC_CTYPE_INLINE=inline -stdlib++-isystem ${_imlui_android_stl}/include/c++/v1")
set(_imlui_android_runtime_archives libc++.a libc++abi.a libc++experimental.a libunwind.a libatomic.a
                                    libclang_rt.builtins-${_imlui_android_arch}-android.a)
list(JOIN _imlui_android_runtime_archives ":" _imlui_android_runtime_archives)
set(_imlui_android_link
    -resource-dir=${_imlui_android_res} -static-libstdc++ -L${_imlui_android_stl}/lib -Wl,--build-id=sha1
    -Wl,--as-needed -Wl,--no-undefined -Wl,--gc-sections -Wl,--icf=safe -Wl,-z,max-page-size=16384
    -Wl,--exclude-libs=${_imlui_android_runtime_archives})
list(JOIN _imlui_android_link " " _imlui_android_link)
set(CMAKE_SHARED_LINKER_FLAGS_INIT "${_imlui_android_link}")
set(CMAKE_MODULE_LINKER_FLAGS_INIT "${_imlui_android_link}")
set(CMAKE_EXE_LINKER_FLAGS_INIT    "${_imlui_android_link}")

# `import std`: the driver doesn't find the module manifest with -print-file-name (it isn't in a toolchain search
# path), so CMake is told where it is.
set(CMAKE_CXX_STDLIB_MODULES_JSON "${_imlui_android_stl}/lib/libc++.modules.json")

set(CMAKE_FIND_ROOT_PATH "${_imlui_android_stl}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
