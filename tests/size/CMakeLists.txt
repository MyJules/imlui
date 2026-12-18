# The size budget (docs/development.md, "Size budget"): what the core and each optional feature weigh in a shipped
# program, checked against tests/size/budget.cmake so a change that makes them heavier fails instead of going unseen.
# Ship builds only (Release, no dev paths, embedded files, no sanitizers: the clang-ship and clang-linux-ship presets,
# with the tests; android-arm64-size, android-x86_64-size and web-size, the probes alone, IMLUI_SIZE_PROBES): in any
# other build the sizes mean nothing, and no probe is built.
#
# The probes: one program (probe.cpp, the smallest app, made by imlui_add_app with Material and its icons, as an app
# is) linked without features (imlui_size_core), with each feature alone (imlui_size_<feature>) and with all of them
# (imlui_size_all). A feature's weight is its probe's size less the core's. Never run, only weighed: test
# `size.budget` (label `size`), run by tools/check.ps1's size stage. What is weighed is what ships:
#   - Windows, Linux: the executable.
#   - Android: the APK (<probe>-<ABI>.apk, built by <probe>_apk: the stripped libmain.so, stored, with the Java and
#     the resources). Each probe's libmain.so goes to a folder of its own (<probe>/): they all have that name.
#   - The web: index.wasm and index.js together (the page and the icon are the same for every probe), uncompressed.
if(NOT CMAKE_BUILD_TYPE STREQUAL "Release" OR IMLUI_DEV_PATHS OR NOT IMLUI_EMBED_RESOURCES OR IMLUI_SANITIZERS)
    return()
endif()

set(features notifications charts audio filedialogs markdown calendar colorpicker table docking keyhints twemoji)
set(probes core ${features} all)
set(programs "")
set(probe_targets "")
foreach(probe IN LISTS probes)
    if(probe STREQUAL "core")
        set(chosen "")
    elseif(probe STREQUAL "all")
        set(chosen ${features})
    else()
        set(chosen ${probe})
    endif()
    set(target imlui_size_${probe})
    imlui_add_app(${target} probe.cpp BACKENDS gui SKINS material ICONS material FEATURES ${chosen}
                  PACKAGE org.imlui.size.${probe})
    imlui_set_warnings(${target})
    imlui_set_hardening(${target})
    if(ANDROID)
        set_target_properties(${target} PROPERTIES LIBRARY_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/${probe})
        # Where imlui_add_app puts the APK (cmake/ImluiAndroid.cmake).
        set(out_dir ${CMAKE_RUNTIME_OUTPUT_DIRECTORY})
        if(NOT out_dir)
            set(out_dir ${CMAKE_CURRENT_BINARY_DIR})
        endif()
        list(APPEND programs "${probe}=${out_dir}/${target}-${ANDROID_ABI}.apk")
        list(APPEND probe_targets ${target}_apk)
    elseif(EMSCRIPTEN)
        # `*` joins the files a probe is weighed as (check_size.cmake adds them up).
        list(APPEND programs "${probe}=$<TARGET_FILE_DIR:${target}>/index.wasm*$<TARGET_FILE_DIR:${target}>/index.js")
        list(APPEND probe_targets ${target})
    else()
        list(APPEND programs "${probe}=$<TARGET_FILE:${target}>")
        list(APPEND probe_targets ${target})
    endif()
endforeach()
add_custom_target(imlui_size_probes DEPENDS ${probe_targets})
if(COMMAND imlui_tidy_depends)
    list(TRANSFORM probes PREPEND imlui_size_ OUTPUT_VARIABLE tidy_targets)
    imlui_tidy_depends(${tidy_targets})
endif()

# The toolchain the sizes belong to: another compiler, standard library or target gives other sizes, so a budget is kept
# per toolchain, and a build whose toolchain has none skips the check. Besides the system and the compiler:
#   - Windows: the MSVC version clang targets (its standard library).
#   - Android: the ABI.
#   - The web: Emscripten's version (its libc, libc++, JavaScript glue and wasm-opt come with it).
#   - Linux: the standard library as linked (`static libc++` from clang-linux-ship's CMAKE_CXX_STANDARD_LIBRARIES), and
#     SDL's video drivers, which depend on the dev packages found at configure time: a build with X11 alone (a machine
#     with only the X11 dev files) and one with X11 and Wayland (CI's runner) are two toolchains.
set(toolchain "${CMAKE_SYSTEM_NAME} ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")
if(CMAKE_CXX_SIMULATE_ID)
    string(APPEND toolchain " ${CMAKE_CXX_SIMULATE_ID} ${CMAKE_CXX_SIMULATE_VERSION}")
endif()
if(ANDROID)
    string(APPEND toolchain " ${ANDROID_ABI}")
elseif(EMSCRIPTEN)
    string(APPEND toolchain " Emscripten ${EMSCRIPTEN_VERSION}")
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    if(CMAKE_CXX_STANDARD_LIBRARIES MATCHES "libc\\+\\+\\.a")
        string(APPEND toolchain " static libc++")
    elseif(CMAKE_CXX_FLAGS MATCHES "-stdlib=libc\\+\\+")
        string(APPEND toolchain " libc++")
    endif()
    # The drivers SDL's configure wrote into its build_config/SDL_build_config.h (in a folder named after the build
    # type, which is Release here).
    if(TARGET SDL3-static)
        get_target_property(sdl_dir SDL3-static BINARY_DIR)
        set(sdl_config ${sdl_dir}/include-config-release/build_config/SDL_build_config.h)
        set(drivers "")
        if(EXISTS "${sdl_config}")
            file(STRINGS "${sdl_config}" defines REGEX "^#define SDL_VIDEO_DRIVER_(X11|WAYLAND|KMSDRM) 1$")
            foreach(define IN LISTS defines)
                string(REGEX REPLACE "^#define SDL_VIDEO_DRIVER_([A-Z0-9]+) 1$" "\\1" driver "${define}")
                list(APPEND drivers ${driver})
            endforeach()
        endif()
        if(NOT drivers)
            set(drivers "no windows")
        endif()
        list(JOIN drivers " " drivers)
        string(APPEND toolchain " SDL ${drivers}")
    endif()
endif()
string(REPLACE ";" "|" programs "${programs}")
add_test(NAME size.budget
         COMMAND ${CMAKE_COMMAND} "-DTOOLCHAIN=${toolchain}" -DBUDGET=${CMAKE_CURRENT_SOURCE_DIR}/budget.cmake
                 "-DPROGRAMS=${programs}" -P ${CMAKE_CURRENT_SOURCE_DIR}/check_size.cmake)
set_tests_properties(size.budget PROPERTIES LABELS size TIMEOUT 60 SKIP_REGULAR_EXPRESSION "size budget: skipped")
