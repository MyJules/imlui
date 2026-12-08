# The library targets, included by the top-level CMakeLists.txt with add_subdirectory(src); paths here are relative to
# this folder (CMAKE_CURRENT_SOURCE_DIR):
#
#   imlui_lua    the Lua wrapper (module `lua`)
#   imlui_glob   the resource manifests' glob patterns (module `imlui.resources.glob`), shared with the resource tools
#   imlui_core   every other module under src/
#   imlui        what apps link in the build tree, with the alias imlui::imlui: the library's own files
#                (resources/resources.lua, the generated module imlui.embedded.imlui), linking imlui_core PUBLIC
#
# An installed package exports imlui_core as imlui::imlui (the modules: CMake only builds the BMIs of the modules an
# imported target holds itself, so that's the target an app must link), imlui_lua as imlui::imlui_lua and an embedded
# copy of the files (imlui_files_install, below) as imlui::imlui_files, which imlui::imlui links.

# ------------------------------------------------------------------ Lua wrapper (module `lua`)
# Its own library: the resource tools evaluate manifests with it, and imlui_rc can't depend on the imlui library,
# which embeds its own files with imlui_rc.
add_library(imlui_lua STATIC)
target_sources(imlui_lua
    PUBLIC
        FILE_SET CXX_MODULES
        BASE_DIRS ${CMAKE_CURRENT_SOURCE_DIR}
        FILES wrap/lua.cppm
)
target_link_libraries(imlui_lua PRIVATE ext::lua)
target_compile_features(imlui_lua PUBLIC cxx_std_23)
set_target_properties(imlui_lua PROPERTIES EXPORT_NAME imlui_lua)
imlui_set_warnings(imlui_lua)
# imlui_set_hardening's -ftrapv is part of how a module is compiled: clang refuses to import a BMI built with a
# different setting. So for the library it's a usage requirement (imlui_core links imlui_lua PUBLIC): whatever imports
# its modules in Debug is compiled with it too, and the BMIs an app rebuilds from an installed package match the app.
imlui_trapv_flag(imlui_trapv)
if(imlui_trapv)
    target_compile_options(imlui_lua PUBLIC $<$<CONFIG:Debug>:${imlui_trapv}>)
endif()
# The same for sanitizers (IMLUI_SANITIZERS, cmake/ImluiSanitizers.cmake): a module compiled with -fsanitize=address
# can't be imported by a translation unit compiled without it, and its objects need the sanitizer runtime at link time.
# So every target that links imlui gets the flags, the app's own targets included, however imlui was added.
if(IMLUI_SANITIZER_COMPILE_OPTIONS)
    target_compile_options(imlui_lua INTERFACE ${IMLUI_SANITIZER_COMPILE_OPTIONS})
    target_link_options(imlui_lua INTERFACE ${IMLUI_SANITIZER_LINK_OPTIONS})
endif()
# And for link-time optimization (IMLUI_LTO, cmake/ImluiLto.cmake), so calls between an app and imlui are inlined too.
if(IMLUI_LTO)
    target_compile_options(imlui_lua INTERFACE ${IMLUI_LTO_COMPILE_OPTIONS})
    target_link_options(imlui_lua INTERFACE ${IMLUI_LTO_LINK_OPTIONS})
endif()

# ------------------------------------------------------------------ glob patterns (module `imlui.resources.glob`)
# Its own library, like imlui_lua: the resource tools select a manifest's files with it at build time, and the library
# matches a dev source folder's reads against the same patterns (ResourceSelection), but imlui_rc can't link imlui_core.
# It links imlui_lua only for the flags its importers need (-ftrapv in Debug, the sanitizers).
add_library(imlui_glob STATIC)
target_sources(imlui_glob
    PUBLIC
        FILE_SET CXX_MODULES
        BASE_DIRS ${CMAKE_CURRENT_SOURCE_DIR}
        FILES imlui/resources/glob.cppm
)
target_link_libraries(imlui_glob PUBLIC imlui_lua)
target_compile_features(imlui_glob PUBLIC cxx_std_23)
set_target_properties(imlui_glob PROPERTIES EXPORT_NAME imlui_glob)
imlui_set_warnings(imlui_glob)
imlui_set_hardening(imlui_glob)

# ------------------------------------------------------------------ library (modules)
add_library(imlui_core STATIC)
file(GLOB_RECURSE modules CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*.cppm)
list(REMOVE_ITEM modules ${CMAKE_CURRENT_SOURCE_DIR}/wrap/lua.cppm
                         ${CMAKE_CURRENT_SOURCE_DIR}/imlui/resources/glob.cppm)
# testing/: the UI test support, a library of its own (imlui_testing, below), never part of the library.
list(FILTER modules EXCLUDE REGEX "^${CMAKE_CURRENT_SOURCE_DIR}/testing/")
target_sources(imlui_core
    PUBLIC
        FILE_SET CXX_MODULES
        BASE_DIRS ${CMAKE_CURRENT_SOURCE_DIR}
        FILES ${modules}
)
# Implementation units (`module x;`, no interface): imlui.app.config's definitions. Its other one, default_config.cpp,
# is compiled into the target that holds the library's files (below).
target_sources(imlui_core PRIVATE imlui/app/config.cpp)
# imlui.platform.notifications' implementation for the platform (wrap/notifications.cppm).
if(ANDROID)
    target_sources(imlui_core PRIVATE wrap/notifications_android.cpp)
elseif(WIN32)
    target_sources(imlui_core PRIVATE wrap/notifications_windows.cpp)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_sources(imlui_core PRIVATE wrap/notifications_linux.cpp)
else()
    target_sources(imlui_core PRIVATE wrap/notifications_other.cpp)
endif()
target_link_libraries(imlui_core PUBLIC imlui_lua imlui_glob
                                 PRIVATE ext::lua ext::imgui ext::spdlog ext::stb_image ext::zstd)
# Threads PUBLIC, though only spdlog needs it to link: where it is a compile flag (-pthread: Linux, Android), every
# target that imports the modules must be compiled with it too. CMake compiles imlui_core's modules again for a
# consumer with other flags, with imlui_core's own (spdlog's -pthread included) but against the consumer's `std`, and
# clang refuses a BMI built without -pthread in a compile with it ("POSIX thread support was disabled in precompiled
# file").
find_package(Threads REQUIRED)
target_link_libraries(imlui_core PUBLIC Threads::Threads)
# imlui.platform.window colors the title bar through DWM (DwmSetWindowAttribute) and subclasses the window
# (SetWindowSubclass, comctl32); imlui.platform.process reads the command line as UTF-16 (CommandLineToArgvW, shell32);
# imlui.platform.system_fonts asks for the font folder (SHGetKnownFolderPath, shell32; CoTaskMemFree, ole32);
# imlui.platform.permissions reads the privacy settings (RegGetValueW, advapi32); the notifications are WinRT toasts
# (notifications_windows.cpp, runtimeobject).
if(WIN32)
    target_link_libraries(imlui_core PRIVATE dwmapi shell32 ole32 comctl32 advapi32 runtimeobject)
endif()
# The browser's side of the wrappers (imlui.platform.clipboard, pref_path, file_dialogs, user_file, drop_events):
# linked by whatever links imlui.
if(EMSCRIPTEN)
    set(web_dir ${PROJECT_SOURCE_DIR}/web)
    target_link_options(imlui_core INTERFACE
        "SHELL:--js-library \"${web_dir}/imlui.lib.js\"" "SHELL:--pre-js \"${web_dir}/imlui.pre.js\"")
    set_property(TARGET imlui_core APPEND PROPERTY INTERFACE_LINK_DEPENDS
                 ${web_dir}/imlui.lib.js ${web_dir}/imlui.pre.js)
endif()
# imlui.platform.app_assets reads the APK's assets (AAssetManager: libandroid).
if(ANDROID)
    target_link_libraries(imlui_core PRIVATE android)
endif()
target_compile_features(imlui_core PUBLIC cxx_std_23)
imlui_set_warnings(imlui_core)
imlui_set_hardening(imlui_core) # -ftrapv in Debug, which imlui_lua already makes a usage requirement

# ------------------------------------------------------------------ library (its own files): imlui
# The library carries its own files (imlui.embedded.imlui: resources/ at imlui:/ and the fonts from external/fonts at
# imlui:/fonts/, listed in resources/resources.lua), so an app runs without them next to it; defaultConfig() always
# mounts them, under the .pak archives and folders that override them. They're not part of imlui_core: imlui_core
# declares defaultConfig() and the target that holds the generated module defines it (imlui/app/default_config.cpp,
# an implementation unit of imlui.app.config). So there are two variants without compiling the library twice:
#
#   imlui                linked in the build tree (the tests, an app that adds imlui as a subproject). Embeds as
#                        IMLUI_EMBED_RESOURCES says (OFF in dev builds: the source folders are mounted instead, and
#                        editing them needs no build), with source folders as IMLUI_DEV_PATHS says. Its module is
#                        public: the tests import imlui.embedded.imlui.
#   imlui_files_install  with IMLUI_INSTALL=ON: installed as imlui::imlui_files, always embedded and without source
#                        folders (an installed library can't rely on imlui's checkout). Built by `all`, but nothing in
#                        the build links it, so editing resources/ re-embeds this one target only. Its module is
#                        private: the installed package holds the compiled blob, not a module to import.
function(_imlui_add_library_files target embed dev_paths)
    add_library(${target} STATIC)
    target_sources(${target} PRIVATE imlui/app/default_config.cpp)
    # defaultConfig() gives scripts the whole Lua `debug` library (EngineConfig::fullDebugLibrary) in a dev variant
    # only: the build tree's as IMLUI_DEV_PATHS says, never an install's. Decided here, not in imlui_core, which both
    # variants share: an installed imlui_core must not carry the install build's choice into every app.
    target_compile_definitions(${target} PRIVATE IMLUI_FULL_DEBUG_LIBRARY=$<BOOL:${dev_paths}>)
    imlui_set_warnings(${target})
    imlui_set_hardening(${target})
    imlui_add_resources(${target} resources/resources.lua NAME imlui EMBED ${embed} DEV_PATHS ${dev_paths} ${ARGN})
endfunction()

_imlui_add_library_files(imlui ${IMLUI_EMBED_RESOURCES} ${IMLUI_DEV_PATHS})
target_link_libraries(imlui PUBLIC imlui_core)
add_library(imlui::imlui ALIAS imlui)

if(IMLUI_INSTALL)
    _imlui_add_library_files(imlui_files_install ON OFF PRIVATE)
    # PRIVATE: exported as $<LINK_ONLY:imlui::imlui>, so the imported targets imlui::imlui and imlui::imlui_files link
    # each other (a cycle CMake resolves by repeating them on the link line) without being each other's usage
    # requirement. imlui::imlui links imlui::imlui_files, where its defaultConfig() is.
    target_link_libraries(imlui_files_install PRIVATE imlui_core)
    set_target_properties(imlui_files_install PROPERTIES EXPORT_NAME imlui_files OUTPUT_NAME imlui_files)
    set_target_properties(imlui_core PROPERTIES EXPORT_NAME imlui)
    target_link_libraries(imlui_core INTERFACE $<INSTALL_INTERFACE:imlui::imlui_files>)

    # Here rather than in ImluiInstall.cmake: CMake records where a module file set is installed (the module list it
    # exports) only from install rules in the target's own directory. The modules keep src/'s layout.
    install(TARGETS imlui_core imlui_lua imlui_glob imlui_files_install EXPORT imluiTargets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        FILE_SET CXX_MODULES DESTINATION ${IMLUI_INSTALL_MODULEDIR}
    )
endif()

# ------------------------------------------------------------------ UI test support (imlui_testing, imlui::testing)
# A library of its own with its own files (testing/CMakeLists.txt): an app links it only into its UI test executable.
add_subdirectory(testing)
