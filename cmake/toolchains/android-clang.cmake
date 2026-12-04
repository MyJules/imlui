# CMake toolchain: a host clang cross-compiling for Android against the NDK's sysroot, with a static libc++ built
# from the same LLVM release as the host clang (tools/android/build-toolchain.sh), so `import std;` works. The NDK's
# own libc++ ships no module sources and its clang is older than the one imlui needs.
#
# Variables (on the first configure, -D<name>=... or the environment variable of the same name):
#   IMLUI_ANDROID_LIBCXX  required: the folder build-toolchain.sh installed, <root>/toolchain/llvm-<version>-android
#                         (holds clang-resource/ and one folder per ABI)
#   ANDROID_NDK           required: the NDK root (its sysroot is used; ANDROID_NDK_ROOT and ANDROID_NDK_HOME work too)
#   ANDROID_ABI           arm64-v8a (default) or x86_64
#   ANDROID_PLATFORM      minimum API level, 29 by default ("android-29" works too)
#
# The host clang (clang/clang++ on PATH, or CMAKE_C_COMPILER/CMAKE_CXX_COMPILER) must be the version the libc++ was
# built from: build-toolchain.sh checks that, this file doesn't.
cmake_minimum_required(VERSION 4.0)

# The variables reach try_compile() projects too.
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES ANDROID_ABI ANDROID_PLATFORM ANDROID_NDK IMLUI_ANDROID_LIBCXX)

foreach(_imlui_var IN ITEMS IMLUI_ANDROID_LIBCXX ANDROID_NDK ANDROID_ABI ANDROID_PLATFORM)
  if(NOT ${_imlui_var} AND DEFINED ENV{${_imlui_var}})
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
if(NOT IMLUI_ANDROID_LIBCXX)
  message(FATAL_ERROR "android-clang: set IMLUI_ANDROID_LIBCXX (-D or environment) to the folder "
                      "tools/android/build-toolchain.sh installed (<root>/toolchain/llvm-<version>-android)")
endif()
if(NOT ANDROID_NDK)
  message(FATAL_ERROR "android-clang: set ANDROID_NDK (-D or environment; ANDROID_NDK_ROOT works too) to the NDK root")
endif()
file(TO_CMAKE_PATH "${IMLUI_ANDROID_LIBCXX}" IMLUI_ANDROID_LIBCXX)
file(TO_CMAKE_PATH "${ANDROID_NDK}" ANDROID_NDK)
# Cached, so a later re-configure (a CMakeLists.txt changed) doesn't need the environment any more.
set(IMLUI_ANDROID_LIBCXX "${IMLUI_ANDROID_LIBCXX}" CACHE PATH "libc++ for Android built by build-toolchain.sh" FORCE)
set(ANDROID_NDK "${ANDROID_NDK}" CACHE PATH "Android NDK root" FORCE)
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
set(_imlui_android_common
    "-resource-dir=${_imlui_android_res} -fPIC -ffunction-sections -fdata-sections -funwind-tables -fstack-protector-strong")
set(CMAKE_C_FLAGS_INIT   "${_imlui_android_common}")
set(CMAKE_CXX_FLAGS_INIT
    "${_imlui_android_common} -D__BIONIC_CTYPE_INLINE=inline -stdlib++-isystem ${_imlui_android_stl}/include/c++/v1")
set(_imlui_android_link "-resource-dir=${_imlui_android_res} -static-libstdc++ -L${_imlui_android_stl}/lib -Wl,--build-id=sha1 -Wl,--as-needed -Wl,--no-undefined -Wl,--gc-sections -Wl,-z,max-page-size=16384 -Wl,--exclude-libs=libc++.a:libc++abi.a:libc++experimental.a:libunwind.a:libatomic.a:libclang_rt.builtins-${_imlui_android_arch}-android.a")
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
