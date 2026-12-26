# 4.5: `import std`. Every imlui module, tool and test imports `std` instead of including the standard headers, and
# CMake 4.5 builds the module for any C++20-or-later target it scans for modules (nothing to set: there's no
# CMAKE_CXX_MODULE_STD any more), from the standard library's own module source (the MSVC STL's modules/std.ixx,
# libc++'s or libstdc++'s modules.json), once per set of compile options its importers use (-ftrapv in Debug, the
# sanitizers: clang refuses a BMI built with a different -ftrapv). 4.4 has no `import std` for clang on the MSVC STL.
cmake_minimum_required(VERSION 4.5)
project(imlui VERSION 0.1.0 LANGUAGES C CXX)

# imlui is a library. An app consumes it in one of three ways (docs/getting-started.md, "Adding imlui to your
# project"): add_subdirectory (e.g. a git submodule in vendor/imlui), FetchContent, or find_package(imlui CONFIG) on
# an installed copy (cmake --install). Each gives the targets imlui::imlui, imlui::skin_material and imlui::skin_fluent
# (the skins, add-ons), imlui::icons_material and imlui::icons_fluent (the icon packs), the optional features
# imlui::feature_<name> (imlui::feature_notifications), imlui::imlui_rc and
# imlui::imlui_pack, the test support imlui::testing (with GoogleTest) and the CMake helpers imlui_add_app,
# imlui_add_resources, imlui_add_pak, imlui_set_app_icon, imlui_skin, imlui_icon_pack, imlui_add_skin,
# imlui_add_icon_pack, imlui_set_skins, imlui_set_backends, imlui_feature, imlui_add_feature, imlui_set_features,
# imlui_set_warnings, imlui_set_hardening, imlui_add_lua_definitions, imlui_add_ui_tests, imlui_add_skin_tests and
# imlui_add_feature_tests (cmake/imluiConfig.cmake.in lists what the installed package has; a web build takes imlui as
# source). Built on its own, it builds the library, the tools and the tests. Cross-compiling
# (Android, the web: docs/getting-started.md), it builds the library only and runs build-machine copies of the tools,
# which it builds itself (ImluiResources.cmake).
# Paths below are relative to this project (PROJECT_SOURCE_DIR, CMAKE_CURRENT_*), never to the top-level project, and
# nothing here sets global flags.

# project() sets imlui_VERSION in this folder only. A parent that added imlui (add_subdirectory, or FetchContent, which
# adds it from inside a function) sees it through the cache, as it would see find_package's.
if(NOT PROJECT_IS_TOP_LEVEL)
    set(imlui_VERSION ${imlui_VERSION} CACHE INTERNAL "imlui's version, for the project that added it")
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    message(WARNING "imlui is developed with clang; other compilers are untested.")
endif()

# Output folders and compile_commands.json belong to the top-level project; as a subproject they're its choice.
if(PROJECT_IS_TOP_LEVEL)
    set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/bin)
endif()

# The helpers are functions, so once included here they're callable from the parent project too. ImluiResources also
# defines the options IMLUI_DEV_PATHS and IMLUI_EMBED_RESOURCES (the installed package's config includes it too).
list(APPEND CMAKE_MODULE_PATH ${PROJECT_SOURCE_DIR}/cmake)
include(ImluiWarnings)
include(ImluiSanitizers)
include(ImluiCheckCache) # SDL's configure-check results, shared between build folders
include(ImluiResources)
include(ImluiShaders) # imlui_add_shader, and the targets that compile the shaders again
include(ImluiSkins) # imlui_add_skin, imlui_set_skins, IMLUI_SKINS: which skins and icon packs a program links
# (and ImluiFeatures, included by ImluiSkins: imlui_feature, imlui_set_features, which features a program links)
include(ImluiLto) # IMLUI_LTO: link-time optimization, off by default
include(ImluiSections) # a section per function, and the linker dropping the unreached ones
include(ImluiLuaDefinitions) # imlui_add_lua_definitions: an app's editor definitions as a build step
include(ImluiUiTests) # imlui_add_ui_tests: an app's scripted UI tests as CTests (links imlui::testing)
include(ImluiSkinTests) # imlui_add_skin_tests: the skin test kit on a program's skins, as CTests (imlui::testing)
include(ImluiFeatureTests) # imlui_add_feature_tests: a feature's tests with that feature alone, as CTests
include(ImluiWeb) # imlui_add_app in a web build
include(ImluiAndroid) # imlui_add_app: an app's target, an executable or on Android libmain.so and its APK

# Not by default when cross-compiling (Android): ctest runs the tests on the build machine, which can't run them.
if(PROJECT_IS_TOP_LEVEL AND NOT CMAKE_CROSSCOMPILING)
    set(_imlui_tests_default ON)
else()
    set(_imlui_tests_default OFF)
endif()
option(IMLUI_BUILD_TESTS "Build the imlui unit and smoke tests" ${_imlui_tests_default})
unset(_imlui_tests_default)
# The size probes alone (tests/size), in a build without the tests: a cross-compiled ship build (the presets
# android-arm64-size, android-x86_64-size and web-size), whose probes ctest weighs on the build machine. With the
# tests they are always there in a ship build.
option(IMLUI_SIZE_PROBES "Build the size probes (tests/size) in a build without the tests" OFF)
# The tests in a real browser (tests/web), in a web build: the preset web-tests.
option(IMLUI_WEB_TESTS "Build the browser tests' apps (tests/web) in a web build; needs Node.js, and Chrome to run" OFF)
# Install rules and the CMake package (find_package(imlui CONFIG), cmake/ImluiInstall.cmake). An installed library
# can't read its source folders, so with IMLUI_INSTALL=ON an embedded copy of the library's own files is built for the
# install (imlui_files_install, src/CMakeLists.txt), whatever IMLUI_EMBED_RESOURCES says; the build itself (the tests,
# the tools) still follows IMLUI_EMBED_RESOURCES, so a dev build doesn't rebuild the library when they change.
option(IMLUI_INSTALL "Add imlui's install rules and CMake package (an embedded copy of its files for the install)"
       ${PROJECT_IS_TOP_LEVEL})
# Where an install puts the vendored headers the modules include (their global module fragments), relative to the
# prefix: their targets' INSTALL_INTERFACE include folders (external/CMakeLists.txt) and the install rules agree on it.
# The module interface units go to IMLUI_INSTALL_MODULEDIR (src/CMakeLists.txt).
include(GNUInstallDirs)
set(IMLUI_INSTALL_EXT_INCLUDEDIR ${CMAKE_INSTALL_INCLUDEDIR}/imlui/ext)
set(IMLUI_INSTALL_MODULEDIR ${CMAKE_INSTALL_INCLUDEDIR}/imlui/modules)

add_subdirectory(external)

# ------------------------------------------------------------------ library (imlui, imlui_core, ...: src/)
add_subdirectory(src)

# ------------------------------------------------------------------ resource tools (imlui_rc, imlui_pack)
add_subdirectory(tools)

# ------------------------------------------------------------------ install rules and package config
if(IMLUI_INSTALL)
    include(ImluiInstall)
endif()

# ------------------------------------------------------------------ tests
if(IMLUI_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
elseif(IMLUI_SIZE_PROBES)
    enable_testing()
    add_subdirectory(tests/size)
endif()
if(EMSCRIPTEN AND IMLUI_WEB_TESTS)
    enable_testing()
    add_subdirectory(tests/web)
endif()

# ------------------------------------------------------------------ `tidy`, `lua_check`: top level only
# clang-tidy and lua-language-server (LuaLS) on imlui's own sources.
if(PROJECT_IS_TOP_LEVEL)
    include(ImluiTidy)
    include(ImluiLuaCheck)
endif()
