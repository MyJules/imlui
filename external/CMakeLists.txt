# Third-party code vendored into the project. Everything here is plain C/C++
# compiled as ordinary libraries; the rest of the project consumes it only
# through the C++20 module wrappers in src/wrap.
#
# Target names. imlui is often a subproject (add_subdirectory, FetchContent), so its vendored libraries must not take
# the names an app's own copies would use. Each library is a target named imlui_ext_<name>, reached through the alias
# ext::<name>; nothing else in imlui names them.
#   - Lua, ImGui, stb_image, zstd, spdlog and GoogleTest are built here from their sources (not through their own
#     CMakeLists.txt, which would define the targets `spdlog`, `gtest`, ...), so they never clash, whatever the app
#     adds before or after imlui.
#   - spdlog and GoogleTest: when the app already has them (the targets spdlog::spdlog, GTest::gtest_main exist when
#     imlui is added), imlui uses the app's copy instead of building its own, so an executable links one copy.
#   - SDL3 is the exception: its CMakeLists.txt does a lot of platform work (the per-platform drivers, Wayland protocol
#     generation, Cocoa), so it's added with add_subdirectory and keeps its upstream target names (`SDL3-static`,
#     `SDL3_Headers`, the aliases `SDL3::SDL3`, `SDL3::SDL3-static`, `SDL3::Headers`). When the app already has the
#     target `SDL3::SDL3` (its own copy, or find_package(SDL3)), imlui uses it; an app that adds its own SDL3 after imlui
#     must check `if(NOT TARGET SDL3::SDL3)` first. An executable can only hold one SDL anyway (its C symbols).
# A library taken from the app can't be part of an installed imlui package: IMLUI_INSTALL=ON then stops the configure.
#
# The libraries the modules need (their headers are in the wrappers' global module fragments) are part of an installed
# package (cmake/ImluiInstall.cmake): exported as imlui::ext_<name>, their headers installed under
# ${IMLUI_INSTALL_EXT_INCLUDEDIR}/<name> (the INSTALL_INTERFACE include folders below), so an app that imports the
# installed modules rebuilds their BMIs with the same headers and definitions.
set(ext_include ${IMLUI_INSTALL_EXT_INCLUDEDIR})
find_package(Threads REQUIRED)

# imlui_ext_<name>: an INTERFACE target for the app's own copy of a library (<app_target>), its headers as system
# headers (our warning flags must not judge them; an IMPORTED target's already are, an app's own target's aren't).
function(_imlui_use_app_library name app_target)
    if(IMLUI_INSTALL AND NOT name MATCHES "^gtest") # GoogleTest is only for the tests: nothing installed needs it
        message(FATAL_ERROR "imlui: IMLUI_INSTALL=ON, but the project already has ${app_target}, which imlui would "
                            "use instead of its own copy, and an installed package can't carry the project's copy. "
                            "Install imlui from its own build.")
    endif()
    get_target_property(real ${app_target} ALIASED_TARGET)
    if(NOT real)
        set(real ${app_target})
    endif()
    add_library(imlui_ext_${name} INTERFACE)
    target_link_libraries(imlui_ext_${name} INTERFACE ${real})
    target_include_directories(imlui_ext_${name} SYSTEM INTERFACE
                               $<TARGET_PROPERTY:${real},INTERFACE_INCLUDE_DIRECTORIES>)
    add_library(ext::${name} ALIAS imlui_ext_${name})
    message(STATUS "imlui: using the project's ${app_target}")
endfunction()

# ---------------------------------------------------------------- Lua 5.5 (as C++)
# Compiled as C++ in one translation unit (lua_cxx/imlui_lua.cpp includes Lua's onelua.c): a Lua error is a C++
# exception (imlui_lua_error, lua_cxx/imlui_lua_error.h) instead of a longjmp, so the C++ frames it unwinds run their
# destructors. The Lua API therefore has C++ linkage: its headers are included without extern "C" (src/wrap/lua.cppm).
add_library(imlui_ext_lua STATIC ${CMAKE_CURRENT_SOURCE_DIR}/lua_cxx/imlui_lua.cpp)
target_include_directories(imlui_ext_lua PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/lua;${CMAKE_CURRENT_SOURCE_DIR}/lua_cxx>"
    $<INSTALL_INTERFACE:${ext_include}/lua>)
# SYSTEM: our targets see the vendored headers as system headers, so our warning flags
# (cmake/ImluiWarnings.cmake) don't fire inside them. Same for every ext target below.
set_target_properties(imlui_ext_lua PROPERTIES CXX_SCAN_FOR_MODULES OFF SYSTEM ON EXPORT_NAME ext_lua)
if(WIN32)
    target_compile_definitions(imlui_ext_lua PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
# Lua relies on signed integer arithmetic wrapping (e.g. a hex float's exponent, `0x1p99999999999`, in
# lua_strx2number), which -fwrapv makes defined; without it, UBSan (clang-asan, clang-fuzz) aborts on such source.
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(imlui_ext_lua PRIVATE -fwrapv)
endif()
add_library(ext::lua ALIAS imlui_ext_lua)

# ---------------------------------------------------------------- SDL 3.4.20 (`SDL3-static`, see the top of this file)
# Windowing, input and events (src/wrap/window.cppm), and the GPU API of the SDL_GPU renderer
# (src/wrap/gpu_backend.cppm). Trimmed to what its CMake build needs: no test/, examples/, docs/, build-scripts/ or IDE
# projects. Only the static library, and only the parts imlui uses: video (with OpenGL and Vulkan), events and GPU
# (Direct3D 12, Vulkan and Metal, as the platform has them). The other subsystems (audio, the 2D renderer, camera,
# joystick and gamepad, haptic, HIDAPI, power, sensor, dialogs) are off; their functions still exist and fail
# (imgui_impl_sdl3 asks for gamepads and gets none).
# Android: the same options. SDL's Android core (src/core/android) is always built, and guards the JNI callbacks of
# the subsystems that are off (joystick, haptic) or sends them to SDL's own layer (audio); OpenGL ES (SDL_OPENGLES, on
# by default) gives the EGL context the OpenGL renderer asks for, and Vulkan the SDL_GPU one. SDL's Java side
# (android-project/) is compiled into an app's APK by imlui_add_app (cmake/ImluiAndroid.cmake), so SDL_ANDROID_JAR
# (SDL3.jar) is off. HIDAPI's Android file (src/hidapi/android/hid.cpp, C++) is compiled whatever SDL_HIDAPI says.
# SDL's configure checks (about 170 try_compiles, minutes on Windows) are shared between build folders
# (cmake/ImluiCheckCache.cmake: recorded once per toolchain, as SDL_PRESEED does for MSVC with fixed values).
if(TARGET SDL3::SDL3)
    _imlui_use_app_library(sdl3 SDL3::SDL3)
else()
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    foreach(option SDL_SHARED SDL_TEST_LIBRARY SDL_TESTS SDL_EXAMPLES SDL_INSTALL SDL_UNINSTALL SDL_INSTALL_DOCS
                   SDL_AUDIO SDL_RENDER SDL_CAMERA SDL_JOYSTICK SDL_HAPTIC SDL_HIDAPI SDL_POWER SDL_SENSOR
                   SDL_DIALOG SDL_XINPUT)
        set(${option} OFF CACHE BOOL "" FORCE)
    endforeach()
    # SDL_GPU and the Vulkan loader support its Vulkan driver needs (SDL loads vulkan-1 at run time: nothing to link).
    foreach(option SDL_GPU SDL_VULKAN)
        set(${option} ON CACHE BOOL "" FORCE)
    endforeach()
    if(ANDROID) # an option that exists only there: set elsewhere it would leave an unused cache entry
        set(SDL_ANDROID_JAR OFF CACHE BOOL "" FORCE)
    endif()
    # A GitHub archive has no REVISION.txt: without a revision SDL would ask git, which would describe imlui's checkout.
    set(SDL_REVISION "SDL-release-3.4.20" CACHE STRING "" FORCE)
    imlui_check_cache_begin(sdl3 ${CMAKE_CURRENT_SOURCE_DIR}/SDL)
    add_subdirectory(SDL EXCLUDE_FROM_ALL)
    imlui_check_cache_end(sdl3)
    # Its own install rules are off; ours install the library and its headers under the private folder instead.
    # No module scanning, as for the other vendored libraries: CMake would also build the module `std` for its C++
    # sources (with SDL's flags), which import nothing.
    set_target_properties(SDL3-static PROPERTIES CXX_SCAN_FOR_MODULES OFF SYSTEM ON EXPORT_NAME ext_sdl3)
    if(WIN32) # its fallbacks to the CRT's itoa family, which the CRT headers mark deprecated
        target_compile_definitions(SDL3-static PRIVATE _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_DEPRECATE)
    endif()
    set_target_properties(SDL3_Headers PROPERTIES SYSTEM ON EXPORT_NAME ext_sdl3_headers)
    # The generated SDL_revision.h first, as SDL's own target has it.
    set(sdl_build_include ${CMAKE_CURRENT_BINARY_DIR}/SDL/include-revision ${CMAKE_CURRENT_SOURCE_DIR}/SDL/include)
    set_property(TARGET SDL3_Headers PROPERTY INTERFACE_INCLUDE_DIRECTORIES
                 "$<BUILD_INTERFACE:${sdl_build_include}>" $<INSTALL_INTERFACE:${ext_include}/SDL>)
    add_library(ext::sdl3 ALIAS SDL3-static)
endif()

# ---------------------------------------------------------------- Dear ImGui
set(IMGUI_DIR ${CMAKE_CURRENT_SOURCE_DIR}/imgui)
add_library(imlui_ext_imgui STATIC
    ${IMGUI_DIR}/imgui.cpp
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp
    ${IMGUI_DIR}/imgui_demo.cpp
    ${IMGUI_DIR}/backends/imgui_impl_sdl3.cpp
    ${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp
    ${IMGUI_DIR}/backends/imgui_impl_sdlgpu3.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/imlui_imgui_assert.cpp
)
target_include_directories(imlui_ext_imgui PUBLIC
    "$<BUILD_INTERFACE:${IMGUI_DIR};${IMGUI_DIR}/backends;${CMAKE_CURRENT_SOURCE_DIR}>"
    $<INSTALL_INTERFACE:${ext_include}/imgui>)
target_compile_definitions(imlui_ext_imgui PUBLIC
    IMGUI_DISABLE_OBSOLETE_FUNCTIONS
    IMGUI_USER_CONFIG="imlui_imconfig.h")
# Nothing links the system's GL library: imgui_impl_opengl3 loads it at run time (its own loader: opengl32.dll,
# libGL.so.1, ...) and imlui.platform.opengl_backend asks SDL for the few entry points it calls, so a system without
# GL dev files (no libGL.so to link, as on a Linux system without libgl-dev) builds too.
target_link_libraries(imlui_ext_imgui PUBLIC ext::sdl3 ${CMAKE_DL_LIBS})
if(ANDROID)
    # OpenGL ES 3.0 instead of desktop OpenGL (src/wrap/opengl_backend.cppm). With IMGUI_IMPL_OPENGL_ES3,
    # imgui_impl_opengl3 calls the ES 3 functions directly instead of loading them, so it links GLESv3 (by name, from
    # the NDK's sysroot: there's no FindOpenGL target for it). PUBLIC, so the wrapper, which includes the backend's
    # header, and an installed package's importers say the same.
    target_link_libraries(imlui_ext_imgui PUBLIC GLESv3 EGL)
    target_compile_definitions(imlui_ext_imgui PUBLIC IMGUI_IMPL_OPENGL_ES3)
endif()
# Third-party code is not ours to scan for modules.
set_target_properties(imlui_ext_imgui PROPERTIES CXX_SCAN_FOR_MODULES OFF SYSTEM ON EXPORT_NAME ext_imgui)
add_library(ext::imgui ALIAS imlui_ext_imgui)

# ---------------------------------------------------------------- spdlog 1.15.3
# Built from its sources as spdlog's own CMakeLists.txt builds its static library with the default options: the
# compiled library (SPDLOG_COMPILED_LIB) with the bundled fmt.
if(TARGET spdlog::spdlog)
    _imlui_use_app_library(spdlog spdlog::spdlog)
else()
    set(SPDLOG_DIR ${CMAKE_CURRENT_SOURCE_DIR}/spdlog)
    add_library(imlui_ext_spdlog STATIC
        ${SPDLOG_DIR}/src/spdlog.cpp ${SPDLOG_DIR}/src/stdout_sinks.cpp ${SPDLOG_DIR}/src/color_sinks.cpp
        ${SPDLOG_DIR}/src/file_sinks.cpp ${SPDLOG_DIR}/src/async.cpp ${SPDLOG_DIR}/src/cfg.cpp
        ${SPDLOG_DIR}/src/bundled_fmtlib_format.cpp
    )
    target_include_directories(imlui_ext_spdlog PUBLIC $<BUILD_INTERFACE:${SPDLOG_DIR}/include>
                                                       $<INSTALL_INTERFACE:${ext_include}/spdlog>)
    target_compile_definitions(imlui_ext_spdlog PUBLIC SPDLOG_COMPILED_LIB)
    target_link_libraries(imlui_ext_spdlog PUBLIC Threads::Threads)
    # Android's log (liblog: __android_log_write), for the logcat sink src/wrap/log.cppm uses there; spdlog's own
    # CMakeLists.txt links it the same way, so an app's spdlog::spdlog has it too.
    if(ANDROID)
        target_link_libraries(imlui_ext_spdlog PUBLIC log)
    endif()
    set_target_properties(imlui_ext_spdlog PROPERTIES CXX_SCAN_FOR_MODULES OFF SYSTEM ON EXPORT_NAME ext_spdlog)
    add_library(ext::spdlog ALIAS imlui_ext_spdlog)
endif()

# ---------------------------------------------------------------- GoogleTest 1.17.0
# Only googletest/ is vendored (no gmock, docs, samples or tests), and only the tests use it (IMLUI_BUILD_TESTS). Built
# from its sources (gtest-all.cc, gtest_main.cc) as its CMakeLists.txt builds them, with the project's C runtime.
if(IMLUI_BUILD_TESTS)
    if(TARGET GTest::gtest_main)
        _imlui_use_app_library(gtest_main GTest::gtest_main)
    else()
        set(GTEST_DIR ${CMAKE_CURRENT_SOURCE_DIR}/googletest/googletest)
        add_library(imlui_ext_gtest STATIC ${GTEST_DIR}/src/gtest-all.cc)
        add_library(imlui_ext_gtest_main STATIC ${GTEST_DIR}/src/gtest_main.cc)
        foreach(target imlui_ext_gtest imlui_ext_gtest_main)
            # gtest-all.cc includes src/*.cc relative to googletest/.
            target_include_directories(${target} PRIVATE ${GTEST_DIR})
            # SYSTEM only helps consumers; gtest's own sources include its headers as user headers.
            set_target_properties(${target} PROPERTIES CXX_SCAN_FOR_MODULES OFF SYSTEM ON)
        endforeach()
        target_include_directories(imlui_ext_gtest PUBLIC ${GTEST_DIR}/include)
        target_link_libraries(imlui_ext_gtest PUBLIC Threads::Threads)
        target_link_libraries(imlui_ext_gtest_main PUBLIC imlui_ext_gtest)
        # clang 21+ warns about a char8_t -> char32_t cast in gtest-printers.h.
        include(CheckCXXCompilerFlag)
        check_cxx_compiler_flag(-Wno-character-conversion IMLUI_HAS_WNO_CHARACTER_CONVERSION)
        if(IMLUI_HAS_WNO_CHARACTER_CONVERSION)
            target_compile_options(imlui_ext_gtest PRIVATE -Wno-character-conversion)
            target_compile_options(imlui_ext_gtest_main PRIVATE -Wno-character-conversion)
        endif()
        add_library(ext::gtest_main ALIAS imlui_ext_gtest_main)
    endif()
endif()

# ---------------------------------------------------------------- stb_image 2.34 (C)
# Only the PNG and JPEG decoders, decoding from memory (resources), with a size limit. The definitions are PUBLIC so
# the wrapper module (src/wrap/stb_image.cppm) sees the same declarations.
add_library(imlui_ext_stb_image STATIC ${CMAKE_CURRENT_SOURCE_DIR}/imlui_stb_image.c)
target_include_directories(imlui_ext_stb_image PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/stb>
                                                      $<INSTALL_INTERFACE:${ext_include}/stb>)
target_compile_definitions(imlui_ext_stb_image PUBLIC
    STBI_ONLY_PNG STBI_ONLY_JPEG STBI_NO_STDIO STBI_NO_LINEAR STBI_MAX_DIMENSIONS=16384)
set_target_properties(imlui_ext_stb_image PROPERTIES LINKER_LANGUAGE C SYSTEM ON EXPORT_NAME ext_stb_image)
add_library(ext::stb_image ALIAS imlui_ext_stb_image)
# ---------------------------------------------------------------- stb_image_write 1.19 (C)
# Only for the UI test library (imlui_testing: its screenshot comparison writes PNGs); never linked by imlui, so a
# shipped app doesn't carry it. Writes to memory (no stdio).
add_library(imlui_ext_stb_image_write STATIC ${CMAKE_CURRENT_SOURCE_DIR}/imlui_stb_image_write.c)
target_include_directories(imlui_ext_stb_image_write PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/stb>)
target_compile_definitions(imlui_ext_stb_image_write PUBLIC STBI_WRITE_NO_STDIO)
set_target_properties(imlui_ext_stb_image_write PROPERTIES LINKER_LANGUAGE C SYSTEM ON)
add_library(ext::stb_image_write ALIAS imlui_ext_stb_image_write)
# ---------------------------------------------------------------- zstd 1.5.7
# Only lib/common, lib/compress and lib/decompress are vendored (no legacy formats, dictionary builder, programs
# or tests). The runtime (imlui) links only the decompressor; the build-time resource tools (tools/) also link the
# compressor. Single-threaded, no hand-written assembly (portable across the MSVC and GNU targets clang builds), no
# tracing hooks (ZSTD_TRACE=0: on ELF targets they're weak undefined symbols a shared library would look up at load).
set(ZSTD_DIR ${CMAKE_CURRENT_SOURCE_DIR}/zstd/lib)
file(GLOB ZSTD_COMMON_SOURCES CONFIGURE_DEPENDS ${ZSTD_DIR}/common/*.c)
file(GLOB ZSTD_DECOMPRESS_SOURCES CONFIGURE_DEPENDS ${ZSTD_DIR}/decompress/*.c)
file(GLOB ZSTD_COMPRESS_SOURCES CONFIGURE_DEPENDS ${ZSTD_DIR}/compress/*.c)
add_library(imlui_ext_zstd STATIC ${ZSTD_COMMON_SOURCES} ${ZSTD_DECOMPRESS_SOURCES})
add_library(imlui_ext_zstd_compress STATIC ${ZSTD_COMPRESS_SOURCES})
foreach(target imlui_ext_zstd imlui_ext_zstd_compress)
    target_include_directories(${target} PUBLIC $<BUILD_INTERFACE:${ZSTD_DIR}>
                                                $<INSTALL_INTERFACE:${ext_include}/zstd>)
    target_compile_definitions(${target} PRIVATE ZSTD_DISABLE_ASM ZSTD_LEGACY_SUPPORT=0 ZSTD_MULTITHREAD_SUPPORT_DEFAULT=0
                                                 ZSTD_TRACE=0)
    set_target_properties(${target} PROPERTIES LINKER_LANGUAGE C SYSTEM ON)
endforeach()
target_link_libraries(imlui_ext_zstd_compress PUBLIC imlui_ext_zstd) # lib/common lives in the decompressor
set_target_properties(imlui_ext_zstd PROPERTIES EXPORT_NAME ext_zstd)
add_library(ext::zstd ALIAS imlui_ext_zstd)
add_library(ext::zstd_compress ALIAS imlui_ext_zstd_compress)
