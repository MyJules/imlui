# Third-party code vendored into the project. Everything here is plain C/C++
# compiled as ordinary libraries; the rest of the project consumes it only
# through the C++20 module wrappers in src/wrap.
#
# Target names. imlui is often a subproject (add_subdirectory, FetchContent), so its vendored libraries must not take
# the names an app's own copies would use. Each library is a target named imlui_ext_<name>, reached through the alias
# ext::<name>; nothing else in imlui names them.
#   - Lua, ImGui, stb_image, zstd and GoogleTest are built here from their sources (not through their own
#     CMakeLists.txt, which would define the targets `gtest`, ...), so they never clash, whatever the app adds before
#     or after imlui.
#   - GoogleTest: when the app already has it (the target GTest::gtest_main exists when imlui is added), imlui uses the
#     app's copy instead of building its own, so an executable links one copy.
#   - SDL3 is the exception: its CMakeLists.txt does a lot of platform work (the per-platform drivers, Wayland protocol
#     generation, Cocoa), so it's added with add_subdirectory and keeps its upstream target names (`SDL3-static`,
#     `SDL3_Headers`, the aliases `SDL3::SDL3`, `SDL3::SDL3-static`, `SDL3::Headers`). When the app already has the
#     target `SDL3::SDL3` (its own copy, or find_package(SDL3)), imlui uses it; an app that adds its own SDL3 after
#     imlui must check `if(NOT TARGET SDL3::SDL3)` first. An executable can only hold one SDL anyway (its C symbols).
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
    # GoogleTest is the exception: the install then ships none, and a skin test program built against it uses the
    # project's own (imlui_add_skin_tests: GTest::gtest).
    if(IMLUI_INSTALL AND NOT name MATCHES "^gtest")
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
# Windowing, input and events (src/imlui/features/window/sdl_window.cppm), and the GPU API of the SDL_GPU renderer
# (src/imlui/features/window/gpu_backend.cppm). Trimmed to what its CMake build needs: no test/, examples/, docs/, build-scripts/ or IDE
# projects. Only the static library, and only the parts imlui uses: video (with OpenGL and Vulkan), events, GPU
# (Direct3D 12, Vulkan and Metal, as the platform has them) and the file dialogs (src/wrap/file_dialogs.cppm). The other
# subsystems (audio, the 2D renderer, camera, joystick and gamepad, haptic, HIDAPI, power, sensor) are off (audio:
# SDL's own SDL_InitSubSystem, SDL_QuitSubSystem and SDL_PumpEvents reach its audio core and drivers, about 116 KB in
# every program; the audio feature plays through miniaudio, below, linked only with it); their
# functions still exist and fail (imgui_impl_sdl3 asks for gamepads and gets none). Built without its dynamic API
# (below) and with a section per function (cmake/ImluiSections.cmake), so a program links only the SDL code it
# reaches: about 1.1 MB instead of 1.7.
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
                   SDL_XINPUT)
        set(${option} OFF CACHE BOOL "" FORCE)
    endforeach()
    # SDL_GPU and the Vulkan loader support its Vulkan driver needs (SDL loads vulkan-1 at run time: nothing to link), and
    # the file dialogs. Set, not left to SDL's defaults: a build folder may have them off from an earlier version.
    foreach(option SDL_GPU SDL_VULKAN SDL_DIALOG)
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
    # No dynamic API: its table (src/dynapi/SDL_dynapi.c) refers to every SDL function, so the linker kept all of SDL,
    # the subsystems that are off included. SDL takes no switch for it from outside (defining SDL_DYNAMIC_API is an
    # #error in SDL_dynapi.h); it turns it off itself under SDL_THREAD_SAFETY_ANALYSIS, its documented flag for
    # clang's thread-safety analysis (SDL_mutex.h), which otherwise only adds attributes nothing reads without
    # -Wthread-safety and makes three internal lock variables non-static. Already off on Android and Emscripten.
    # What it costs: the SDL3_DYNAMIC_API environment variable can't swap in another SDL library at run time.
    target_compile_definitions(SDL3-static PRIVATE SDL_THREAD_SAFETY_ANALYSIS)
    # SDL's own footprint switch (SDL_internal.h): without the optimized blitters (SDL_blit_auto/N/A/0/1.c), RLE and
    # YUV surfaces, every surface conversion takes the generic SDL_Blit_Slow. SDL's code keeps conversion reachable
    # whatever imlui calls (SDL_PostInitMouse makes a 1x1 color cursor at every video init, each platform's
    # CreateCursor converts the cursor's surface), so only this drops the tables (-343 KB on Windows). imlui blits no
    # surfaces itself: SDL only converts a cursor's or (off Windows) the window icon's pixels, once, a few KB each.
    # Also off: SDL's software 2D renderer, which imlui never creates (it draws through SDL_GPU).
    target_compile_definitions(SDL3-static PRIVATE SDL_LEAN_AND_MEAN)
    # And SDL's copy of stb_image (src/video/SDL_stb.c, its switch SDL_DISABLE_STB): SDL_LoadPNG and the conversion of
    # camera (MJPG) frames, which imlui never asks for (it decodes images with its own stb_image, ext::stb_image), but
    # which surface conversion keeps reachable. Those then fail with an error. -56.5 KB on Windows, -52 KB on Android.
    target_compile_definitions(SDL3-static PRIVATE SDL_DISABLE_STB)
    # Its files get a section per function like every target here (cmake/ImluiSections.cmake): without that
    # SDL_video.c is one 50 KB .text that keeps its window-surface and software-framebuffer paths (and through them
    # the blitters, pixel conversion and the 2D renderer) as soon as any window function is used.
    set_target_properties(SDL3_Headers PROPERTIES SYSTEM ON EXPORT_NAME ext_sdl3_headers)
    # The generated SDL_revision.h first, as SDL's own target has it.
    set(sdl_build_include ${CMAKE_CURRENT_BINARY_DIR}/SDL/include-revision ${CMAKE_CURRENT_SOURCE_DIR}/SDL/include)
    set_property(TARGET SDL3_Headers PROPERTY INTERFACE_INCLUDE_DIRECTORIES
                 "$<BUILD_INTERFACE:${sdl_build_include}>" $<INSTALL_INTERFACE:${ext_include}/SDL>)
    add_library(ext::sdl3 ALIAS SDL3-static)
endif()

# ---------------------------------------------------------------- Dear ImGui
set(imgui_dir ${CMAKE_CURRENT_SOURCE_DIR}/imgui)
add_library(imlui_ext_imgui STATIC
    ${imgui_dir}/imgui.cpp
    ${imgui_dir}/imgui_draw.cpp
    ${imgui_dir}/imgui_tables.cpp
    ${imgui_dir}/imgui_widgets.cpp
    ${imgui_dir}/imgui_demo.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/imlui_imgui_assert.cpp
)
target_include_directories(imlui_ext_imgui PUBLIC
    "$<BUILD_INTERFACE:${imgui_dir};${CMAKE_CURRENT_SOURCE_DIR}>"
    $<INSTALL_INTERFACE:${ext_include}/imgui>)
target_compile_definitions(imlui_ext_imgui PUBLIC
    IMGUI_DISABLE_OBSOLETE_FUNCTIONS
    IMGUI_USER_CONFIG="imlui_imconfig.h")
# ImGui's demo window (the ImGuiDemo element) is a debugging aid, 12,000 lines of code a build you ship needn't
# carry: by default it follows IMLUI_DEV_PATHS (ImluiResources.cmake, included before this folder), so dev builds have
# it and ship, packed, Android and web builds don't. Off, imgui_demo.cpp still compiles, to the empty stubs ImGui
# gives under IMGUI_DISABLE_DEMO_WINDOWS, so ImGuiDemo stays registered and shows nothing. PUBLIC, as the other ImGui
# config macros: every TU that includes imgui.h (imlui's modules' global module fragments, an app's, an installed
# package's importers) sees the configuration the library was built with.
option(IMLUI_IMGUI_DEMO "Compile Dear ImGui's demo window (the ImGuiDemo element); default IMLUI_DEV_PATHS"
       ${IMLUI_DEV_PATHS})
if(NOT IMLUI_IMGUI_DEMO)
    target_compile_definitions(imlui_ext_imgui PUBLIC IMGUI_DISABLE_DEMO_WINDOWS)
endif()
# The linker dropping the functions nothing reaches (cmake/ImluiSections.cmake), for every program, an app's included:
# every one links Dear ImGui.
target_link_options(imlui_ext_imgui INTERFACE ${IMLUI_SECTION_LINK_OPTIONS})
# Third-party code is not ours to scan for modules.
set_target_properties(imlui_ext_imgui PROPERTIES CXX_SCAN_FOR_MODULES OFF SYSTEM ON EXPORT_NAME ext_imgui)
add_library(ext::imgui ALIAS imlui_ext_imgui)

# ---------------------------------------------------------------- Dear ImGui's backends for a window
# SDL and the renderers: the window feature's (src/imlui/features/window), so a program that links another backend alone
# (the terminal) has neither these nor SDL.
add_library(imlui_ext_imgui_sdl STATIC
    ${imgui_dir}/backends/imgui_impl_sdl3.cpp
    ${imgui_dir}/backends/imgui_impl_opengl3.cpp
    ${imgui_dir}/backends/imgui_impl_sdlgpu3.cpp
)
target_include_directories(imlui_ext_imgui_sdl PUBLIC
    $<BUILD_INTERFACE:${imgui_dir}/backends> $<INSTALL_INTERFACE:${ext_include}/imgui>)
# Nothing links the system's GL library: imgui_impl_opengl3 loads it at run time (its own loader: opengl32.dll,
# libGL.so.1, ...) and imlui.platform.opengl_backend asks SDL for the few entry points it calls, so a system without
# GL dev files (no libGL.so to link, as on a Linux system without libgl-dev) builds too.
target_link_libraries(imlui_ext_imgui_sdl PUBLIC imlui_ext_imgui ext::sdl3 ${CMAKE_DL_LIBS})
if(ANDROID)
    # OpenGL ES 3.0 instead of desktop OpenGL (src/imlui/features/window/opengl_backend.cppm). With IMGUI_IMPL_OPENGL_ES3,
    # imgui_impl_opengl3 calls the ES 3 functions directly instead of loading them, so it links GLESv3 (by name, from
    # the NDK's sysroot: there's no FindOpenGL target for it). PUBLIC, so the wrapper, which includes the backend's
    # header, and an installed package's importers say the same.
    target_link_libraries(imlui_ext_imgui_sdl PUBLIC GLESv3 EGL)
    target_compile_definitions(imlui_ext_imgui_sdl PUBLIC IMGUI_IMPL_OPENGL_ES3)
elseif(EMSCRIPTEN)
    # OpenGL ES 3.0 is WebGL 2 there. Link options every app needs: WebGL 2 only, a heap that grows, and a stack as big
    # as a desktop thread's (Emscripten's default is 64 KiB; rendering the element tree recurses).
    target_compile_definitions(imlui_ext_imgui_sdl PUBLIC IMGUI_IMPL_OPENGL_ES3)
    target_link_options(imlui_ext_imgui_sdl INTERFACE
        -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=1MB)
endif()
set_target_properties(imlui_ext_imgui_sdl PROPERTIES CXX_SCAN_FOR_MODULES OFF SYSTEM ON EXPORT_NAME ext_imgui_sdl)
add_library(ext::imgui_sdl ALIAS imlui_ext_imgui_sdl)

# ---------------------------------------------------------------- GoogleTest 1.17.0
# Only googletest/ is vendored (no gmock, docs, samples or tests). Built from its sources (gtest-all.cc, gtest_main.cc)
# as its CMakeLists.txt builds them, with the project's C runtime. imlui's tests use it (IMLUI_BUILD_TESTS), and an app
# that added imlui as a subproject may link it for its own C++ tests: imlui::gtest and imlui::gtest_main (not the names
# GTest::gtest and GTest::gtest_main, which an app's find_package(GTest) defines). Always defined, built only when
# something links them (EXCLUDE_FROM_ALL) unless imlui's own tests are built: an app that doesn't use them compiles
# nothing for them, and configuring them runs no check. When the app has GoogleTest already (GTest::gtest_main exists
# when imlui is added), they are the app's copy. Installed (imlui's own copy) with imlui::testing, under the same names
# imlui::gtest and imlui::gtest_main, its headers in ${IMLUI_INSTALL_EXT_INCLUDEDIR}/googletest: a skin test program
# (imlui_add_skin_tests) links it.
if(TARGET GTest::gtest_main)
    _imlui_use_app_library(gtest_main GTest::gtest_main)
    if(TARGET GTest::gtest)
        _imlui_use_app_library(gtest GTest::gtest)
    else()
        add_library(imlui_ext_gtest INTERFACE) # the app's gtest_main links its gtest
        target_link_libraries(imlui_ext_gtest INTERFACE imlui_ext_gtest_main)
    endif()
else()
    set(gtest_dir ${CMAKE_CURRENT_SOURCE_DIR}/googletest/googletest)
    add_library(imlui_ext_gtest STATIC ${gtest_dir}/src/gtest-all.cc)
    add_library(imlui_ext_gtest_main STATIC ${gtest_dir}/src/gtest_main.cc)
    foreach(target IN ITEMS imlui_ext_gtest imlui_ext_gtest_main)
        # gtest-all.cc includes src/*.cc relative to googletest/.
        target_include_directories(${target} PRIVATE ${gtest_dir})
        # SYSTEM only helps consumers; gtest's own sources include its headers as user headers.
        set_target_properties(${target} PROPERTIES CXX_SCAN_FOR_MODULES OFF SYSTEM ON)
        # clang 21+ warns about a char8_t -> char32_t cast in gtest-printers.h. A generator expression, not a
        # check_cxx_compiler_flag: no configure-time compile for a library most builds never compile.
        target_compile_options(${target} PRIVATE
            $<$<AND:$<CXX_COMPILER_ID:Clang>,$<VERSION_GREATER_EQUAL:$<CXX_COMPILER_VERSION>,21>>:-Wno-character-conversion>)
        if(NOT (PROJECT_IS_TOP_LEVEL AND IMLUI_BUILD_TESTS) AND NOT IMLUI_INSTALL)
            set_target_properties(${target} PROPERTIES EXCLUDE_FROM_ALL ON)
        endif()
    endforeach()
    set_target_properties(imlui_ext_gtest PROPERTIES EXPORT_NAME gtest)
    set_target_properties(imlui_ext_gtest_main PROPERTIES EXPORT_NAME gtest_main)
    target_include_directories(imlui_ext_gtest PUBLIC $<BUILD_INTERFACE:${gtest_dir}/include>
                                                      $<INSTALL_INTERFACE:${ext_include}/googletest>)
    target_link_libraries(imlui_ext_gtest PUBLIC Threads::Threads)
    target_link_libraries(imlui_ext_gtest_main PUBLIC imlui_ext_gtest)
    add_library(ext::gtest ALIAS imlui_ext_gtest)
    add_library(ext::gtest_main ALIAS imlui_ext_gtest_main)
endif()
add_library(imlui::gtest ALIAS imlui_ext_gtest)
add_library(imlui::gtest_main ALIAS imlui_ext_gtest_main)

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
# PNG writing (src/imlui/image/encode.cppm): screenshot() and the UI tests' screenshot comparison. Only a program that
# reaches it keeps it (a section per function). Writes to memory (no stdio). Installed as imlui::ext_stb_image_write.
add_library(imlui_ext_stb_image_write STATIC ${CMAKE_CURRENT_SOURCE_DIR}/imlui_stb_image_write.c)
target_include_directories(imlui_ext_stb_image_write PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/stb>
                                                            $<INSTALL_INTERFACE:${ext_include}/stb>)
target_compile_definitions(imlui_ext_stb_image_write PUBLIC STBI_WRITE_NO_STDIO)
set_target_properties(imlui_ext_stb_image_write PROPERTIES LINKER_LANGUAGE C SYSTEM ON
                                                           EXPORT_NAME ext_stb_image_write)
add_library(ext::stb_image_write ALIAS imlui_ext_stb_image_write)
# ---------------------------------------------------------------- miniaudio 0.11.26 (C)
# For the audio feature (src/imlui/features/audio), the only target that links it, so a program without the feature
# carries none of it: miniaudio 0.11.26 (external/miniaudio/miniaudio.h, mackron/miniaudio at tag 0.11.26, 877ea4a7;
# public domain or MIT-0, stock), the output device on each platform (WASAPI; Core Audio; PulseAudio, ALSA; AAudio,
# OpenSL ES; Web Audio; and its null backend, for the tests) and the WAV, FLAC and MP3 decoders it carries (dr_libs), with
# stb_vorbis 1.25 for Ogg Vorbis (external/stb/stb_vorbis.c, nothings/stb at 21866938, public domain or MIT, stock).
# Compiled in one C file, external/imlui_miniaudio.c. What the feature doesn't use is compiled out: the engine, node
# graph and resource manager, the encoders, the generators, and the backends that only stand in for better ones
# (DirectSound, WinMM, JACK, sndio, audio(4), OSS) or that nothing registers (custom). The options are PUBLIC, so the
# wrapper modules (src/imlui/features/audio/) see the same declarations. stb_vorbis keeps its defaults: miniaudio's
# glue uses its push API and its stdio functions.
add_library(imlui_ext_miniaudio STATIC ${CMAKE_CURRENT_SOURCE_DIR}/imlui_miniaudio.c)
target_include_directories(imlui_ext_miniaudio PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/miniaudio> $<INSTALL_INTERFACE:${ext_include}/miniaudio>)
target_include_directories(imlui_ext_miniaudio PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/stb)
target_compile_definitions(imlui_ext_miniaudio PUBLIC
    MA_NO_ENGINE MA_NO_NODE_GRAPH MA_NO_RESOURCE_MANAGER MA_NO_ENCODING MA_NO_GENERATION
    MA_NO_DSOUND MA_NO_WINMM MA_NO_JACK MA_NO_SNDIO MA_NO_AUDIO4 MA_NO_OSS MA_NO_CUSTOM)
# The backends' libraries are loaded at run time (dlopen, LoadLibrary): nothing to link but the loader on Linux.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_libraries(imlui_ext_miniaudio PUBLIC ${CMAKE_DL_LIBS} m pthread)
endif()
set_target_properties(imlui_ext_miniaudio PROPERTIES LINKER_LANGUAGE C SYSTEM ON EXPORT_NAME ext_miniaudio)
add_library(ext::miniaudio ALIAS imlui_ext_miniaudio)
# ---------------------------------------------------------------- SDL's camera drivers (C)
# For the camera feature (src/imlui/features/camera), the only target that links it: Media Foundation's driver on
# Windows, V4L2's on Linux, from the SDL above, which is built without them. They are compiled into one C file,
# external/imlui_sdl_camera.c, with SDL's own private headers and definitions, so they are of the same SDL. It has
# what they need of SDL's camera core, by internals to look at again with every new SDL. Android and the web have
# imlui's own code; elsewhere, without the kernel's V4L2 header, and with an app's own SDL (no sources to compile), there
# is no such target, and the feature says that there are no cameras.
if(TARGET SDL3-static AND (WIN32 OR (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND EXISTS "/usr/include/linux/videodev2.h")))
    add_library(imlui_ext_sdl_camera STATIC ${CMAKE_CURRENT_SOURCE_DIR}/imlui_sdl_camera.c)
    target_include_directories(imlui_ext_sdl_camera
        PRIVATE $<TARGET_PROPERTY:SDL3-static,INCLUDE_DIRECTORIES>
        INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>)
    target_compile_definitions(imlui_ext_sdl_camera PRIVATE $<TARGET_PROPERTY:SDL3-static,COMPILE_DEFINITIONS>)
    target_link_libraries(imlui_ext_sdl_camera PUBLIC ext::sdl3)
    if(WIN32)
        target_link_libraries(imlui_ext_sdl_camera PUBLIC mfuuid ole32 cfgmgr32)
    endif()
    set_target_properties(imlui_ext_sdl_camera PROPERTIES LINKER_LANGUAGE C SYSTEM ON EXPORT_NAME ext_sdl_camera)
    add_library(ext::sdl_camera ALIAS imlui_ext_sdl_camera)
endif()
# ---------------------------------------------------------------- HarfBuzz 15.2.0 (C++)
# For the textshaping feature (src/imlui/features/textshaping), the only target that links it: HarfBuzz 15.2.0
# (external/harfbuzz, the release archive harfbuzz-15.2.0.tar.xz; "Old MIT" license, COPYING; the tables generated from
# Microsoft's USE data are MIT, src/ms-use/COPYING), stock. Only src/ is vendored, less the subsetter, the tests, the
# generators and the integrations with other platforms' shapers and font libraries (CoreText, DirectWrite, GDI,
# Uniscribe, FreeType, GLib, Graphite2, WebAssembly). Compiled in one file, external/imlui_harfbuzz.cc (HarfBuzz's own
# amalgamation less those). HB_TINY, HarfBuzz's smallest predefined configuration (its CONFIG.md): the OpenType shaper
# for every script and its own Unicode data, without AAT, the legacy `kern` table, variations, glyph names, drawing,
# color and thread safety (the feature shapes on the main thread). PUBLIC, so the wrapper module sees the same
# declarations.
add_library(imlui_ext_harfbuzz STATIC ${CMAKE_CURRENT_SOURCE_DIR}/imlui_harfbuzz.cc)
target_include_directories(imlui_ext_harfbuzz PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/harfbuzz/src> $<INSTALL_INTERFACE:${ext_include}/harfbuzz>)
target_compile_definitions(imlui_ext_harfbuzz PUBLIC HB_TINY)
set_target_properties(imlui_ext_harfbuzz PROPERTIES CXX_SCAN_FOR_MODULES OFF SYSTEM ON EXPORT_NAME ext_harfbuzz)
add_library(ext::harfbuzz ALIAS imlui_ext_harfbuzz)
# ---------------------------------------------------------------- SheenBidi 3.1.0 (C)
# For the textshaping feature too: the Unicode bidirectional algorithm (external/sheenbidi, Tehreer/SheenBidi at tag
# v3.1.0; Apache License 2.0, LICENSE and NOTICE), stock. Only Headers/ and Source/ are vendored. Compiled as its own
# unity build (SB_CONFIG_UNITY, external/imlui_sheenbidi.c), without the experimental text API.
add_library(imlui_ext_sheenbidi STATIC ${CMAKE_CURRENT_SOURCE_DIR}/imlui_sheenbidi.c)
target_include_directories(imlui_ext_sheenbidi PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/sheenbidi/Headers> $<INSTALL_INTERFACE:${ext_include}/sheenbidi>)
target_include_directories(imlui_ext_sheenbidi PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/sheenbidi/Source)
target_compile_definitions(imlui_ext_sheenbidi PRIVATE SB_CONFIG_UNITY)
set_target_properties(imlui_ext_sheenbidi PROPERTIES LINKER_LANGUAGE C SYSTEM ON EXPORT_NAME ext_sheenbidi)
add_library(ext::sheenbidi ALIAS imlui_ext_sheenbidi)
# ---------------------------------------------------------------- zstd 1.5.7
# Only lib/common, lib/compress and lib/decompress are vendored (no legacy formats, dictionary builder, programs
# or tests). The runtime (imlui) links only the decompressor; the build-time resource tools (tools/) also link the
# compressor. Single-threaded, no hand-written assembly (portable across the MSVC and GNU targets clang builds), no
# tracing hooks (ZSTD_TRACE=0: on ELF targets they're weak undefined symbols a shared library would look up at load).
set(zstd_dir ${CMAKE_CURRENT_SOURCE_DIR}/zstd/lib)
file(GLOB zstd_common_sources CONFIGURE_DEPENDS ${zstd_dir}/common/*.c)
file(GLOB zstd_decompress_sources CONFIGURE_DEPENDS ${zstd_dir}/decompress/*.c)
file(GLOB zstd_compress_sources CONFIGURE_DEPENDS ${zstd_dir}/compress/*.c)
add_library(imlui_ext_zstd STATIC ${zstd_common_sources} ${zstd_decompress_sources})
add_library(imlui_ext_zstd_compress STATIC ${zstd_compress_sources})
foreach(target IN ITEMS imlui_ext_zstd imlui_ext_zstd_compress)
    target_include_directories(${target} PUBLIC $<BUILD_INTERFACE:${zstd_dir}>
                                                $<INSTALL_INTERFACE:${ext_include}/zstd>)
    target_compile_definitions(${target} PRIVATE ZSTD_DISABLE_ASM ZSTD_LEGACY_SUPPORT=0
                                                 ZSTD_MULTITHREAD_SUPPORT_DEFAULT=0 ZSTD_TRACE=0)
    set_target_properties(${target} PROPERTIES LINKER_LANGUAGE C SYSTEM ON)
endforeach()
target_link_libraries(imlui_ext_zstd_compress PUBLIC imlui_ext_zstd) # lib/common lives in the decompressor
set_target_properties(imlui_ext_zstd PROPERTIES EXPORT_NAME ext_zstd)
add_library(ext::zstd ALIAS imlui_ext_zstd)
add_library(ext::zstd_compress ALIAS imlui_ext_zstd_compress)
