# Install rules and the CMake package: `cmake --install <build> --prefix <prefix>` lays out a prefix that an app finds
# with find_package(imlui CONFIG) (CMAKE_PREFIX_PATH=<prefix>), or that FetchContent_Declare(... FIND_PACKAGE_ARGS)
# prefers to fetching. Included by the top-level CMakeLists.txt when IMLUI_INSTALL is ON (the default when imlui is
# the top-level project). See docs/architecture.md, "Install layout".
#
#   <prefix>/
#     bin/                       imlui_rc, imlui_pack (imported executables imlui::imlui_rc, imlui::imlui_pack), when
#                                built natively: a cross-compiled install has no tools (see below)
#     lib/                       imlui_core (the modules, exported as imlui::imlui), imlui_files (the library's own
#                                files, embedded, and defaultConfig(): imlui::imlui_files), imlui_lua, imlui_glob, the
#                                Fluent skin's imlui_skin_fluent_core (its modules: imlui::skin_fluent) and
#                                imlui_skin_fluent_files (its fonts, embedded: imlui::skin_fluent_files), the icon
#                                packs' imlui_icons_<name>_core (imlui::icons_<name>) and imlui_icons_<name>_files
#                                (imlui::icons_<name>_files) for material and fluent, the test support's
#                                imlui_testing_core (its modules: imlui::testing) and imlui_testing_files (its files,
#                                embedded: imlui::testing_files); all static.
#                                The build tree's targets `imlui`, `imlui_skin_fluent`, `imlui_icons_<name>` and
#                                `imlui_testing` aren't installed.
#     lib/imlui/                 the vendored static libraries   (imlui::ext_lua, ext_imgui, ext_sdl3, ...), and
#                                GoogleTest (imlui::gtest, imlui::gtest_main) for the test programs
#     lib/cmake/imlui/           imluiConfig.cmake, imluiConfigVersion.cmake, imluiTargets*.cmake, cxx-modules/
#                                (module metadata), the helpers (ImluiResources.cmake, ImluiSkins.cmake,
#                                ImluiFeatures.cmake, ImluiFeatureCheck.cmake, ImluiFeatureTests.cmake,
#                                ImluiWarnings.cmake, ImluiLuaDefinitions.cmake, ImluiUiTests.cmake,
#                                ImluiUiTestsDiscover.cmake and uitest.lua (the UI test files' definitions),
#                                ImluiSkinTests.cmake and skin_tests_main.cpp (a skin test program's main()),
#                                ImluiAndroid.cmake and ImluiAndroidApk.cmake),
#                                imlui_icon.ico (the executable icon ImluiResources.cmake compiles in) and android/
#                                (what imlui_add_app packages: ImluiActivity, SDL's Java side, the manifest template,
#                                the theme, the version script, the launcher icon), toolchains/android-clang.cmake
#                                and presets/android.json (the Android presets; IMLUI_CMAKE_DIR is this folder)
#     include/imlui/modules/     the module interface units, as laid out in src/ (imlui/..., wrap/...; Fluent's in
#                                imlui/skin/fluent/); not imlui.embedded.imlui, private to imlui_files, whose archive
#                                holds the blob, nor imlui.embedded.imlui_skin_fluent and the packs' (the packs'
#                                modules are in imlui/icons/<name>/)
#     include/imlui/ext/<name>/  the vendored headers the modules include: lua, imgui, SDL, stb, zstd, miniaudio,
#                                harfbuzz, sheenbidi; and googletest
#     share/imlui/licenses/      imlui's license, the vendored code's and the fonts'
#
# C++20 modules aren't installed as BMIs (they depend on the compiler and its flags): the interface units are, and an
# app's CMake (4.5+, Ninja) rebuilds their BMIs with the app's compiler, from the include folders, definitions and
# link libraries exported with them. That's why the vendored libraries the wrappers include are exported too, with
# their headers under include/imlui/ext/ (a private folder: they don't clash with another copy of the same library),
# and why an install carries the library's own files embedded (imlui_files_install, src/CMakeLists.txt): the generated
# module imlui.embedded.imlui and its blob are installed, the source folders aren't.
include_guard(GLOBAL)
include(CMakePackageConfigHelpers)

set(IMLUI_INSTALL_CMAKEDIR ${CMAKE_INSTALL_LIBDIR}/cmake/imlui)
set(_imlui_ext ${PROJECT_SOURCE_DIR}/external)

# The library (imlui, imlui_lua, imlui_glob) and its modules are installed by src/CMakeLists.txt, the Fluent skin's by
# src/imlui/skin/fluent/CMakeLists.txt: CMake records where a module file set is installed (for the exported module
# list) only from install rules in the target's own directory.

# ------------------------------------------------------------------ resource tools
# Only when built here. Tools taken from IMLUI_HOST_TOOLS_DIR aren't installed: a cross-compiled install holds
# binaries for the target, and an app built against it names build-machine tools with IMLUI_HOST_TOOLS_DIR too.
if(TARGET imlui_rc)
    install(TARGETS imlui_rc imlui_pack EXPORT imluiTargets RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()

# ------------------------------------------------------------------ vendored libraries and their headers
install(TARGETS imlui_ext_lua imlui_ext_imgui imlui_ext_imgui_sdl SDL3-static SDL3_Headers imlui_ext_stb_image
                imlui_ext_zstd imlui_ext_stb_image_write imlui_ext_miniaudio imlui_ext_harfbuzz imlui_ext_sheenbidi
        EXPORT imluiTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}/imlui
)
if(TARGET imlui_ext_sdl_camera) # not on every platform (external/CMakeLists.txt); only the feature's library uses it
    install(TARGETS imlui_ext_sdl_camera EXPORT imluiTargets ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}/imlui)
endif()
# GoogleTest, for a skin test program (imlui_add_skin_tests): imlui's own copy, not one the project brought (an
# INTERFACE target over it, which an install can't carry).
get_target_property(_imlui_gtest_type imlui_ext_gtest TYPE)
if(_imlui_gtest_type STREQUAL "STATIC_LIBRARY")
    install(TARGETS imlui_ext_gtest imlui_ext_gtest_main EXPORT imluiTargets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}/imlui)
    install(DIRECTORY ${_imlui_ext}/googletest/googletest/include/gtest
            DESTINATION ${IMLUI_INSTALL_EXT_INCLUDEDIR}/googletest)
    install(FILES ${_imlui_ext}/googletest/LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/imlui/licenses
            RENAME googletest.txt)
endif()
unset(_imlui_gtest_type)
install(FILES ${_imlui_ext}/lua/lua.h ${_imlui_ext}/lua/lualib.h ${_imlui_ext}/lua/lauxlib.h ${_imlui_ext}/lua/luaconf.h
              ${_imlui_ext}/lua_cxx/imlui_lua_error.h ${_imlui_ext}/lua_cxx/imlui_lua_state.h
        DESTINATION ${IMLUI_INSTALL_EXT_INCLUDEDIR}/lua)
install(FILES ${_imlui_ext}/imgui/imgui.h ${_imlui_ext}/imgui/imconfig.h ${_imlui_ext}/imgui/imgui_internal.h
              ${_imlui_ext}/imgui/imstb_rectpack.h ${_imlui_ext}/imgui/imstb_textedit.h
              ${_imlui_ext}/imgui/imstb_truetype.h
              ${_imlui_ext}/imgui/backends/imgui_impl_sdl3.h ${_imlui_ext}/imgui/backends/imgui_impl_opengl3.h
              ${_imlui_ext}/imgui/backends/imgui_impl_sdlgpu3.h
              ${_imlui_ext}/imgui/backends/imgui_impl_sdlgpu3_shaders.h
              ${_imlui_ext}/imlui_imconfig.h
        DESTINATION ${IMLUI_INSTALL_EXT_INCLUDEDIR}/imgui)
# SDL's public headers, and the SDL_revision.h its build generated in place of the source tree's placeholder.
install(DIRECTORY ${_imlui_ext}/SDL/include/SDL3 DESTINATION ${IMLUI_INSTALL_EXT_INCLUDEDIR}/SDL)
install(FILES $<TARGET_PROPERTY:SDL3-static,BINARY_DIR>/include-revision/SDL3/SDL_revision.h
        DESTINATION ${IMLUI_INSTALL_EXT_INCLUDEDIR}/SDL/SDL3)
install(FILES ${_imlui_ext}/stb/stb_image.h ${_imlui_ext}/stb/stb_image_write.h
        DESTINATION ${IMLUI_INSTALL_EXT_INCLUDEDIR}/stb)
install(FILES ${_imlui_ext}/miniaudio/miniaudio.h DESTINATION ${IMLUI_INSTALL_EXT_INCLUDEDIR}/miniaudio)
# HarfBuzz's public headers are its .h files (the .hh ones are its own).
install(DIRECTORY ${_imlui_ext}/harfbuzz/src/ DESTINATION ${IMLUI_INSTALL_EXT_INCLUDEDIR}/harfbuzz
        FILES_MATCHING PATTERN "*.h" PATTERN "OT" EXCLUDE PATTERN "ms-use" EXCLUDE)
install(DIRECTORY ${_imlui_ext}/sheenbidi/Headers/SheenBidi DESTINATION ${IMLUI_INSTALL_EXT_INCLUDEDIR}/sheenbidi)
install(FILES ${_imlui_ext}/zstd/lib/zstd.h ${_imlui_ext}/zstd/lib/zstd_errors.h
        DESTINATION ${IMLUI_INSTALL_EXT_INCLUDEDIR}/zstd)

set(_imlui_licenses ${CMAKE_INSTALL_DATADIR}/imlui/licenses)
install(FILES ${PROJECT_SOURCE_DIR}/LICENSE DESTINATION ${_imlui_licenses} RENAME imlui.txt)
# Lua's license is the notice at the end of lua.h, which external/lua_cxx/LICENSE.txt copies (the vendored sources
# stay as released; tests/package/licenses.cmake checks the copy against lua.h).
install(FILES ${_imlui_ext}/lua_cxx/LICENSE.txt DESTINATION ${_imlui_licenses} RENAME lua.txt)
install(FILES ${_imlui_ext}/imgui/LICENSE.txt DESTINATION ${_imlui_licenses} RENAME imgui.txt)
install(FILES ${_imlui_ext}/SDL/LICENSE.txt DESTINATION ${_imlui_licenses} RENAME SDL.txt)
install(FILES ${_imlui_ext}/stb/LICENSE DESTINATION ${_imlui_licenses} RENAME stb.txt)
install(FILES ${_imlui_ext}/zstd/LICENSE DESTINATION ${_imlui_licenses} RENAME zstd.txt)
install(FILES ${_imlui_ext}/miniaudio/LICENSE DESTINATION ${_imlui_licenses} RENAME miniaudio.txt)
install(FILES ${_imlui_ext}/harfbuzz/COPYING DESTINATION ${_imlui_licenses} RENAME harfbuzz.txt)
install(FILES ${_imlui_ext}/harfbuzz/src/ms-use/COPYING DESTINATION ${_imlui_licenses} RENAME harfbuzz-ms-use.txt)
install(FILES ${_imlui_ext}/sheenbidi/LICENSE DESTINATION ${_imlui_licenses} RENAME sheenbidi.txt)
install(FILES ${_imlui_ext}/sheenbidi/NOTICE DESTINATION ${_imlui_licenses} RENAME sheenbidi-NOTICE.txt)
install(FILES ${_imlui_ext}/fonts/LICENSE-Roboto.txt ${_imlui_ext}/fonts/LICENSE-MaterialIcons.txt
              ${_imlui_ext}/fonts/LICENSE-Selawik.txt ${_imlui_ext}/fonts/LICENSE-NotoSans.txt
              ${_imlui_ext}/fonts/LICENSE-FluentSystemIcons.txt ${_imlui_ext}/fonts/LICENSE-Twemoji.txt
              ${_imlui_ext}/fonts/LICENSE-Inter.txt
        DESTINATION ${_imlui_licenses})

# ------------------------------------------------------------------ the package
install(EXPORT imluiTargets
    NAMESPACE imlui::
    DESTINATION ${IMLUI_INSTALL_CMAKEDIR}
    CXX_MODULES_DIRECTORY cxx-modules
)
configure_package_config_file(${PROJECT_SOURCE_DIR}/cmake/imluiConfig.cmake.in
    ${PROJECT_BINARY_DIR}/imluiConfig.cmake
    INSTALL_DESTINATION ${IMLUI_INSTALL_CMAKEDIR}
)
# 0.x: a minor version may break the API, so only the same major.minor is compatible.
# imlui's skins, icon packs and features as the package declares them (imluiConfig.cmake includes it), generated from
# what the build declared (imlui_skin, imlui_icon_pack, imlui_feature under src/imlui/), so a new add-on folder needs no
# edit here.
_imlui_write_addons_declarations(${PROJECT_BINARY_DIR}/imluiAddons.cmake)
write_basic_package_version_file(${PROJECT_BINARY_DIR}/imluiConfigVersion.cmake COMPATIBILITY SameMinorVersion)
install(FILES ${PROJECT_BINARY_DIR}/imluiConfig.cmake ${PROJECT_BINARY_DIR}/imluiConfigVersion.cmake
              ${PROJECT_BINARY_DIR}/imluiAddons.cmake
              ${PROJECT_SOURCE_DIR}/cmake/ImluiResources.cmake ${PROJECT_SOURCE_DIR}/cmake/ImluiSkins.cmake
              ${PROJECT_SOURCE_DIR}/cmake/ImluiFeatures.cmake ${PROJECT_SOURCE_DIR}/cmake/ImluiFeatureCheck.cmake
              ${PROJECT_SOURCE_DIR}/cmake/ImluiFeatureTests.cmake
              ${PROJECT_SOURCE_DIR}/cmake/ImluiWarnings.cmake
              ${PROJECT_SOURCE_DIR}/cmake/ImluiLuaDefinitions.cmake
              ${PROJECT_SOURCE_DIR}/cmake/ImluiUiTests.cmake ${PROJECT_SOURCE_DIR}/cmake/ImluiUiTestsDiscover.cmake
              ${PROJECT_SOURCE_DIR}/cmake/ImluiSkinTests.cmake ${PROJECT_SOURCE_DIR}/src/testing/skin_tests_main.cpp
              ${PROJECT_SOURCE_DIR}/src/testing/definitions/uitest.lua
              ${PROJECT_SOURCE_DIR}/cmake/ImluiAndroid.cmake ${PROJECT_SOURCE_DIR}/cmake/ImluiAndroidApk.cmake
        DESTINATION ${IMLUI_INSTALL_CMAKEDIR})
# What imlui_add_app packages into an APK (ImluiAndroid.cmake finds it next to itself), installed by every build, as
# a native install can't tell which builds will use it: the version script, the manifest template, the theme, the
# default launcher icon (imlui's), ImluiActivity and SDL's Java side (SDL's license is SDL.txt, below).
set(_imlui_android ${IMLUI_INSTALL_CMAKEDIR}/android)
install(FILES ${PROJECT_SOURCE_DIR}/android/libmain.map ${PROJECT_SOURCE_DIR}/android/AndroidManifest.xml.in
        DESTINATION ${_imlui_android})
install(FILES ${PROJECT_SOURCE_DIR}/src/resources/icon/icon.png DESTINATION ${_imlui_android} RENAME ic_launcher.png)
install(DIRECTORY ${PROJECT_SOURCE_DIR}/android/res ${PROJECT_SOURCE_DIR}/android/java DESTINATION ${_imlui_android})
install(DIRECTORY ${_imlui_ext}/SDL/android-project/app/src/main/java/ DESTINATION ${_imlui_android}/sdl-java)
# imlui's features' Java sides (imlui_feature_android's JAVA), each folder as android/features/<feature>/java<i>,
# where imluiAddons.cmake's imlui_feature_android lines name them.
get_property(_imlui_features GLOBAL PROPERTY IMLUI_FEATURES_DECLARED)
foreach(_imlui_feature IN LISTS _imlui_features)
    get_property(_imlui_own GLOBAL PROPERTY _IMLUI_FEATURE_ANDROID_OWN_${_imlui_feature})
    get_property(_imlui_dirs GLOBAL PROPERTY _IMLUI_FEATURE_ANDROID_JAVA_${_imlui_feature})
    if(NOT _imlui_own)
        continue()
    endif()
    set(_imlui_i 0)
    foreach(_imlui_dir IN LISTS _imlui_dirs)
        install(DIRECTORY ${_imlui_dir}/ DESTINATION ${_imlui_android}/features/${_imlui_feature}/java${_imlui_i})
        math(EXPR _imlui_i "${_imlui_i} + 1")
    endforeach()
endforeach()
unset(_imlui_features)
unset(_imlui_feature)
unset(_imlui_own)
unset(_imlui_dirs)
unset(_imlui_dir)
unset(_imlui_i)
# The Android toolchain file and the presets an app's CMakePresets.json includes, laid out as in the source tree's
# cmake/ folder: the presets name the toolchain file $env{IMLUI_CMAKE_DIR}/toolchains/android-clang.cmake.
install(FILES ${PROJECT_SOURCE_DIR}/cmake/toolchains/android-clang.cmake
        DESTINATION ${IMLUI_INSTALL_CMAKEDIR}/toolchains)
install(FILES ${PROJECT_SOURCE_DIR}/cmake/presets/android.json DESTINATION ${IMLUI_INSTALL_CMAKEDIR}/presets)
# The executable icon imlui_add_resources compiles into an app on Windows, found next to ImluiResources.cmake.
install(FILES ${PROJECT_SOURCE_DIR}/src/resources/icon/icon.ico DESTINATION ${IMLUI_INSTALL_CMAKEDIR}
        RENAME imlui_icon.ico)

unset(_imlui_ext)
unset(_imlui_licenses)
unset(_imlui_android)
