cmake_minimum_required(VERSION 4.5)
project(imlui_consumer LANGUAGES C CXX)

# A minimal app that consumes imlui the way an app does, in one of the ways docs/getting-started.md describes
# ("Adding imlui to your project"). Configured, built and run by the package tests (tests/package/run.cmake):
#
#   IMLUI_CONSUMER_MODE  subdirectory      add_subdirectory(${IMLUI_SOURCE_DIR})
#                        fetchcontent      FetchContent_Declare(imlui SOURCE_DIR ${IMLUI_SOURCE_DIR}), or
#                                          GIT_REPOSITORY ${IMLUI_GIT_REPOSITORY} GIT_TAG ${IMLUI_GIT_TAG} when set
#                        find_package      find_package(imlui 0.1 CONFIG REQUIRED) (CMAKE_PREFIX_PATH: the install)
#                        fetchcontent_find FetchContent_Declare(... FIND_PACKAGE_ARGS 0.1 CONFIG): must find the
#                                          installed package instead of building the source
#
# It sets its own output folder (out/), as an app may, and uses every helper: imlui_add_app,
# imlui_set_warnings/_hardening, imlui_add_resources (src/resources/, module imlui.embedded.consumer) and imlui_add_pak
# (src/pak/, consumer.pak). It also builds its own C++ tests with imlui's GoogleTest (consumer_gtest:
# imlui::gtest_main), and imlui's skin test kit on its own skin (consumer_plain_skin_tests: imlui_add_skin_tests).
# Small programs check the skins a program links (skins_check.cpp,
# imlui_set_skins): consumer_skins chooses both, Fluent first (its default design), consumer_material Material only and
# consumer_fluent Fluent only, each with its skins' icon packs, consumer_plain the app's own skin (imlui_skin's DIR
# form: src/skin/, deriving from MaterialSkin) alone, consumer_no_skins `none` (it draws no UI), and, added from source,
# consumer_ui_tests the app's choice (imlui_add_ui_tests' APP).
#
#   IMLUI_CONSUMER_OWN_DEPS  ON: the app has its own SDL3 (imlui's vendored sources stand in for the app's copy), with
#                            its upstream target names, added before imlui: imlui must use it, not add a second
#                            `SDL3-static`. See external/CMakeLists.txt.
#   IMLUI_SANITIZERS         as for imlui: the app sets nothing else; its targets get the flags by linking imlui.
#   IMLUI_CONSUMER_UNCHOSEN  ON: also consumer_unchosen, a plain add_executable that links imlui::imlui and chooses no
#                            skin, which must stop the configure with an error naming it (run.cmake checks it).

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/out)

set(IMLUI_CONSUMER_MODE "subdirectory" CACHE STRING
    "How to add imlui: subdirectory, fetchcontent, find_package, fetchcontent_find")
set(IMLUI_SOURCE_DIR "" CACHE PATH "imlui's source folder (subdirectory, fetchcontent)")
set(IMLUI_GIT_REPOSITORY "" CACHE STRING "fetchcontent: a git URL to fetch instead of IMLUI_SOURCE_DIR")
set(IMLUI_GIT_TAG "HEAD" CACHE STRING "fetchcontent: the commit, tag or branch of IMLUI_GIT_REPOSITORY")
option(IMLUI_CONSUMER_OWN_DEPS "Add the app's own SDL3 (before imlui)" OFF)

if(IMLUI_CONSUMER_OWN_DEPS)
    # As an app would add SDL3 as a static library: its subsystems are left as they are.
    set(SDL_SHARED       OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC       ON  CACHE BOOL "" FORCE)
    set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
    set(SDL_REVISION "SDL-release-3.4.20" CACHE STRING "" FORCE)
    add_subdirectory(${IMLUI_SOURCE_DIR}/external/SDL app_sdl EXCLUDE_FROM_ALL)
endif()

if(IMLUI_CONSUMER_MODE STREQUAL "subdirectory")
    add_subdirectory(${IMLUI_SOURCE_DIR} imlui)
elseif(IMLUI_CONSUMER_MODE STREQUAL "fetchcontent")
    include(FetchContent)
    if(IMLUI_GIT_REPOSITORY)
        FetchContent_Declare(imlui GIT_REPOSITORY ${IMLUI_GIT_REPOSITORY} GIT_TAG ${IMLUI_GIT_TAG})
    else()
        FetchContent_Declare(imlui SOURCE_DIR ${IMLUI_SOURCE_DIR})
    endif()
    FetchContent_MakeAvailable(imlui)
elseif(IMLUI_CONSUMER_MODE STREQUAL "find_package")
    find_package(imlui 0.1 CONFIG REQUIRED)
elseif(IMLUI_CONSUMER_MODE STREQUAL "fetchcontent_find")
    include(FetchContent)
    FetchContent_Declare(imlui SOURCE_DIR ${IMLUI_SOURCE_DIR} FIND_PACKAGE_ARGS 0.1 CONFIG)
    FetchContent_MakeAvailable(imlui)
    get_target_property(imported imlui::imlui IMPORTED)
    if(NOT imported)
        message(FATAL_ERROR "FetchContent built imlui from source instead of finding the installed package")
    endif()
else()
    message(FATAL_ERROR "unknown IMLUI_CONSUMER_MODE '${IMLUI_CONSUMER_MODE}'")
endif()
message(STATUS "imlui consumer: ${IMLUI_CONSUMER_MODE}, imlui ${imlui_VERSION}")
if(IMLUI_CONSUMER_OWN_DEPS)
    if(NOT TARGET imlui_ext_sdl3) # imlui's wrapper around the app's SDL3 (external/CMakeLists.txt)
        message(FATAL_ERROR "imlui didn't use the app's SDL3")
    endif()
endif()
if(NOT imlui_VERSION VERSION_EQUAL 0.1.0)
    message(FATAL_ERROR "imlui_VERSION is '${imlui_VERSION}'")
endif()

# The app's UI tests take its skins and packs (imlui_add_ui_tests' APP), declared before the app: they take them when
# the app chooses. A stand-in runner (skins_check.cpp) checks it got the app's choice. imlui::testing only comes
# with imlui added from source.
if(TARGET imlui::testing)
    add_executable(consumer_ui_tests skins_check.cpp)
    target_compile_definitions(consumer_ui_tests PRIVATE CONSUMER_APP_TESTS=1)
    imlui_add_ui_tests(consumer_ui_tests APP consumer LUA_DEFINITIONS NONE)
endif()

# imlui_add_app: the executable here (on Android it would be libmain.so and consumer_apk), linking imlui::imlui. ICON
# is the Android launcher icon and, on Windows, the executable's icon (made by imlui's imlui_rc --png-ico). PERMISSIONS
# adds a generated source (imlui::declarePermissions, before main), which main.lua checks: the names declared work, the
# others raise; `notifications` is the notifications feature's, so FEATURES names it (the installed feature, with its
# permission and Lua names as imluiAddons.cmake declares them). `audio` with AUDIO_FORMATS wav: the program's generated
# formats unit against the installed feature's module. `filedialogs`: with its part for gui, the system's dialogs.
# `twemoji`: the emoji font, a file of the feature's own (embedded, or its .pak).
# PWA and BACKGROUND only matter in a web build.
imlui_add_app(consumer main.cpp PACKAGE org.imlui.consumer LABEL "imlui consumer" ICON icon.png
              BACKENDS gui SKINS material fluent
              FEATURES notifications audio filedialogs twemoji AUDIO_FORMATS wav PERMISSIONS camera notifications PWA
              BACKGROUND "#101418")
if(IMLUI_CONSUMER_OWN_DEPS)
    target_link_libraries(consumer PRIVATE SDL3::SDL3) # one SDL in the executable: the app's
endif()
imlui_set_warnings(consumer)
imlui_set_hardening(consumer)
imlui_add_resources(consumer src/resources/resources.lua NAME consumer)
imlui_add_pak(consumer_data src/pak/resources.lua)
add_dependencies(consumer consumer_data)

# The skins and icon packs a program links: both, Fluent first; Material only; Fluent only.
add_executable(consumer_skins skins_check.cpp)
target_link_libraries(consumer_skins PRIVATE imlui::imlui)
imlui_set_skins(consumer_skins fluent material)
add_executable(consumer_material skins_check.cpp)
target_link_libraries(consumer_material PRIVATE imlui::imlui)
target_compile_definitions(consumer_material PRIVATE CONSUMER_MATERIAL_ONLY=1)
imlui_set_skins(consumer_material material)
add_executable(consumer_fluent skins_check.cpp)
target_link_libraries(consumer_fluent PRIVATE imlui::imlui)
target_compile_definitions(consumer_fluent PRIVATE CONSUMER_FLUENT_ONLY=1)
imlui_set_skins(consumer_fluent fluent)

# The same app for the terminal (on desktops): the backend, with its skin, which is built on one the app doesn't choose,
# and the file dialogs without the system's.
if(NOT ANDROID AND NOT EMSCRIPTEN)
    imlui_add_app(consumer_terminal main.cpp BACKENDS tui SKINS terminal FEATURES filedialogs)
    imlui_add_resources(consumer_terminal src/resources/resources.lua NAME consumer)
endif()

# The app's own skin, in its own folder: one line (the module plain.skin and the entry ::plain::linkedSkin are inferred
# from the name), built on the Material skin it derives from (BASE: linked, and its feature looks inherited), drawing
# with Material's icon pack.
imlui_skin(plain DIR src/skin ICONS material BASE material)
add_executable(consumer_plain skins_check.cpp)
target_link_libraries(consumer_plain PRIVATE imlui::imlui)
target_compile_definitions(consumer_plain PRIVATE CONSUMER_PLAIN_ONLY=1)
imlui_set_skins(consumer_plain plain)

# A program that links imlui and draws no UI: SKINS none, no skin and no icon pack.
add_executable(consumer_no_skins skins_check.cpp)
target_link_libraries(consumer_no_skins PRIVATE imlui::imlui)
target_compile_definitions(consumer_no_skins PRIVATE CONSUMER_NO_SKINS=1)
imlui_set_skins(consumer_no_skins none)

# The app's own C++ on a camera's pictures: modules of a feature's that an app imports, in a library of its own
# (meter.cppm), which links the feature and imlui, and in a program (frames_check.cpp), which names the feature and has
# imlui through the library. And the made-up cameras and the recordings that fail, for an app's tests.
add_library(consumer_meter STATIC)
target_sources(consumer_meter PUBLIC FILE_SET CXX_MODULES FILES meter.cppm)
target_link_libraries(consumer_meter PUBLIC imlui::imlui imlui::feature_camera)
imlui_set_warnings(consumer_meter)
add_executable(consumer_frames frames_check.cpp)
target_link_libraries(consumer_frames PRIVATE consumer_meter imlui::testing_camera imlui::testing_recording)
imlui_set_skins(consumer_frames material)
imlui_set_features(consumer_frames camera recording)
imlui_set_warnings(consumer_frames)

# imlui's skin test kit on the app's skin: every check, as a GoogleTest program (imlui::testing, imlui's GoogleTest),
# whichever way imlui was added. run.cmake runs it. With the charts, whose look the skin inherits from Material (the
# feature's look target for material linked through BASE, from an installed imlui too).
imlui_add_skin_tests(consumer_plain_skin_tests SKINS plain FEATURES charts)

# A program that chooses no skin: a configure error (the check at the end of the configure, cmake/ImluiSkins.cmake).
if(IMLUI_CONSUMER_UNCHOSEN)
    add_executable(consumer_unchosen skins_check.cpp)
    target_link_libraries(consumer_unchosen PRIVATE imlui::imlui)
endif()

# The app's own C++ tests with imlui's GoogleTest (imlui::gtest_main), from source or installed. From source it is built
# because consumer_gtest links it (imlui's targets are EXCLUDE_FROM_ALL in a subproject: an app that links none builds
# none). run.cmake runs it.
if(NOT TARGET imlui::gtest_main)
    message(FATAL_ERROR "imlui (${IMLUI_CONSUMER_MODE}) has no imlui::gtest_main")
endif()
get_target_property(imported imlui::gtest_main IMPORTED)
if(NOT imported)
    get_target_property(excluded imlui_ext_gtest EXCLUDE_FROM_ALL)
    if(NOT excluded)
        message(FATAL_ERROR "imlui's GoogleTest is built by `all` in a subproject (EXCLUDE_FROM_ALL is '${excluded}')")
    endif()
endif()
add_executable(consumer_gtest gtest_test.cpp)
target_link_libraries(consumer_gtest PRIVATE imlui::imlui imlui::gtest_main)
imlui_set_skins(consumer_gtest material)
imlui_set_warnings(consumer_gtest)
