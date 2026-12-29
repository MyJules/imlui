# The library targets, included by the top-level CMakeLists.txt with add_subdirectory(src); paths here are relative to
# this folder (CMAKE_CURRENT_SOURCE_DIR):
#
#   imlui_lua    the Lua wrapper (module `lua`)
#   imlui_glob   the resource manifests' glob patterns (module `imlui.resources.glob`), shared with the resource tools
#   imlui_core   every other module under src/
#   imlui        what apps link in the build tree, with the alias imlui::imlui: the library's own files
#                (resources/resources.lua, the generated module imlui.embedded.imlui), linking imlui_core PUBLIC
#   the add-ons: every folder under imlui/skin/ and imlui/icons/ that has a CMakeLists.txt (one imlui_skin or
#                imlui_icon_pack call, cmake/ImluiSkins.cmake): the skins imlui_skin_material (imlui::skin_material)
#                and imlui_skin_fluent (imlui::skin_fluent), the icon packs imlui_icons_material and
#                imlui_icons_fluent (imlui::icons_material, imlui::icons_fluent), each with its _core target (the
#                modules); and every folder under imlui/features/ that has one (an imlui_feature call,
#                cmake/ImluiFeatures.cmake): the optional features, imlui_feature_notifications
#                (imlui::feature_notifications). Their modules aren't imlui_core's.
#
# Every program that links imlui names its skins (imlui_add_app's SKINS, imlui_set_skins: cmake/ImluiSkins.cmake) and
# the features it uses (FEATURES, imlui_set_features: cmake/ImluiFeatures.cmake; none: the core alone), and links each
# skin's, icon pack's and feature's targets with them.
#
# An installed package exports imlui_core as imlui::imlui (the modules: CMake only builds the BMIs of the modules an
# imported target holds itself, so that's the target an app must link), imlui_lua as imlui::imlui_lua, an embedded
# copy of the files (imlui_files_install, below) as imlui::imlui_files, which imlui::imlui links, the skins' targets as
# imlui::skin_<name> and imlui::skin_<name>_files, and the packs' as imlui::icons_<name> and imlui::icons_<name>_files.

# The library's own folder, for the add-ons below it (imlui_skin, imlui_icon_pack): they get imlui's aliases and
# install rules, and their modules' file set is relative to src/, as the library's.
set(_IMLUI_LIBRARY_SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR})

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
# And for the section per function (cmake/ImluiSections.cmake, added to imlui's own targets by directory): an importer
# compiled without them would make CMake build imlui's modules over again with the importer's flags (`<target>@synth`
# BMIs, beside the library's own, and two of `import std` that collide). The app's own code gets the sections too, so
# its unreached functions are dropped as imlui's are.
if(IMLUI_SECTION_COMPILE_OPTIONS)
    target_compile_options(imlui_lua INTERFACE ${IMLUI_SECTION_COMPILE_OPTIONS})
endif()
# And for link-time optimization (IMLUI_LTO, cmake/ImluiLto.cmake), so calls between an app and imlui are inlined too.
if(IMLUI_LTO)
    target_compile_options(imlui_lua INTERFACE ${IMLUI_LTO_COMPILE_OPTIONS})
    target_link_options(imlui_lua INTERFACE ${IMLUI_LTO_LINK_OPTIONS})
endif()

# ------------------------------------------------------------------ glob patterns (module `imlui.resources.glob`)
# Its own library, like imlui_lua: the resource tools select a manifest's files with it at build time, and the library
# matches a dev source folder's reads against the same patterns (ResourceSelection), but imlui_rc can't link imlui_core.
# With it, for the same reason, the list of imlui's own texts (module `imlui.language.own_texts`).
# It links imlui_lua only for the flags its importers need (-ftrapv in Debug, the sanitizers).
add_library(imlui_glob STATIC)
target_sources(imlui_glob
    PUBLIC
        FILE_SET CXX_MODULES
        BASE_DIRS ${CMAKE_CURRENT_SOURCE_DIR}
        FILES imlui/resources/glob.cppm
              imlui/language/own_texts.cppm
)
target_link_libraries(imlui_glob PUBLIC imlui_lua)
target_compile_features(imlui_glob PUBLIC cxx_std_23)
set_target_properties(imlui_glob PROPERTIES EXPORT_NAME imlui_glob)
imlui_set_warnings(imlui_glob)
imlui_set_hardening(imlui_glob)

# ------------------------------------------------------------------ library (modules)
add_library(imlui_core STATIC)
# Direct3D 12's vertices for a picture's shader.
imlui_add_shader(imlui/image/shaders/picture_vertex.slang MODULE imlui.image.picture_vertex_code
                 NAMESPACE imlui::picture_vertex_code OUTPUT imlui/image/picture_vertex_code.cppm
                 STAGE vertex FORMS dxil)
file(GLOB_RECURSE modules CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*.cppm)
list(REMOVE_ITEM modules ${CMAKE_CURRENT_SOURCE_DIR}/wrap/lua.cppm
                         ${CMAKE_CURRENT_SOURCE_DIR}/imlui/resources/glob.cppm
                         ${CMAKE_CURRENT_SOURCE_DIR}/imlui/language/own_texts.cppm)
# testing/: the UI test support, a library of its own (imlui_testing, below), never part of the library. The add-ons'
# folders (every imlui/skin/<name>/, imlui/icons/<name>/ and imlui/features/<name>/ with a CMakeLists.txt): targets of
# their own, which a program links only when it chooses them.
_imlui_addon_folders(imlui_icon_folders ${CMAKE_CURRENT_SOURCE_DIR}/imlui/icons)
_imlui_addon_folders(imlui_skin_folders ${CMAKE_CURRENT_SOURCE_DIR}/imlui/skin)
_imlui_addon_folders(imlui_feature_folders ${CMAKE_CURRENT_SOURCE_DIR}/imlui/features)
foreach(folder ${CMAKE_CURRENT_SOURCE_DIR}/testing ${imlui_icon_folders} ${imlui_skin_folders} ${imlui_feature_folders})
    set(kept "")
    foreach(module IN LISTS modules)
        string(FIND "${module}" "${folder}/" at)
        if(NOT at EQUAL 0)
            list(APPEND kept ${module})
        endif()
    endforeach()
    set(modules ${kept})
endforeach()
target_sources(imlui_core
    PUBLIC
        FILE_SET CXX_MODULES
        BASE_DIRS ${CMAKE_CURRENT_SOURCE_DIR}
        FILES ${modules}
)
# Implementation units (`module x;`, no interface): imlui.app.config's definitions, imlui.skin.linked's,
# imlui.theme.linked_icons' and imlui.features.linked's. Their other ones are compiled elsewhere: default_config.cpp
# into the target that holds the library's files (below), and the definitions of linkedSkins(), linkedIconPacks() and
# linkedFeatures() into each program (cmake/ImluiSkins.cmake, cmake/ImluiFeatures.cmake).
target_sources(imlui_core PRIVATE imlui/app/config.cpp imlui/skin/linked.cpp imlui/theme/linked_icons.cpp
                                  imlui/features/linked.cpp)
target_link_libraries(imlui_core PUBLIC imlui_lua imlui_glob
                                 PRIVATE ext::lua ext::imgui ext::stb_image ext::stb_image_write ext::zstd)
# Threads, for imlui's own threads (std::thread: the background runner, the audio service), PUBLIC: where it is
# a compile flag (-pthread: Linux, Android), every target that imports the modules must be compiled with it too. CMake
# compiles imlui_core's modules again for a consumer with other flags, with imlui_core's own (-pthread included) but
# against the consumer's `std`, and clang refuses a BMI built without -pthread in a compile with it ("POSIX thread
# support was disabled in precompiled file").
find_package(Threads REQUIRED)
target_link_libraries(imlui_core PUBLIC Threads::Threads)
# imlui.platform.process reads the command line as UTF-16 (CommandLineToArgvW, shell32); imlui.platform.system_fonts and
# imlui.platform.os_services ask for the OS's folders (SHGetKnownFolderPath, shell32; CoTaskMemFree, ole32);
# imlui.platform.permissions reads the privacy settings (RegGetValueW, advapi32).
if(WIN32)
    target_link_libraries(imlui_core PRIVATE shell32 ole32 advapi32)
endif()
# The browser's side of the wrappers (imlui.platform.clipboard, pref_path, drop_events; the file dialogs' is the
# filedialogs feature's, features/filedialogs/web): linked by whatever links imlui.
if(EMSCRIPTEN)
    set(web_dir ${PROJECT_SOURCE_DIR}/web)
    target_link_options(imlui_core INTERFACE
        "SHELL:--js-library \"${web_dir}/imlui.lib.js\"" "SHELL:--pre-js \"${web_dir}/imlui.pre.js\"")
    set_property(TARGET imlui_core APPEND PROPERTY INTERFACE_LINK_DEPENDS
                 ${web_dir}/imlui.lib.js ${web_dir}/imlui.pre.js)
endif()
# imlui.platform.app_assets reads the APK's assets (AAssetManager: libandroid), through SDL's activity and JNI
# environment, as the permissions and the dynamic colors do; imlui.platform.log_output writes to logcat
# (__android_log_write: liblog).
if(ANDROID)
    target_link_libraries(imlui_core PRIVATE android log ext::sdl3)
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

# ------------------------------------------------------------------ skins, icon packs, features: what a program chooses
# Every add-on folder (above): the icon packs first (imlui/icons/<name>/: imlui_icon_pack(<name>)), then the skins
# (imlui/skin/<name>/: imlui_skin(<name> ICONS <pack>)), each declared to imlui_set_skins under its folder's name, then
# the features (imlui/features/<name>/: imlui_feature(<name>)), declared to imlui_set_features.
# In the order of their names, but for those that build on a later one (camera on video, recording on camera).
foreach(feature IN ITEMS camera recording)
    list(REMOVE_ITEM imlui_feature_folders ${CMAKE_CURRENT_SOURCE_DIR}/imlui/features/${feature})
    list(APPEND imlui_feature_folders ${CMAKE_CURRENT_SOURCE_DIR}/imlui/features/${feature})
endforeach()
foreach(folder IN LISTS imlui_icon_folders imlui_skin_folders imlui_feature_folders)
    add_subdirectory(${folder})
endforeach()

# A program that links imlui chooses its skins: the check at the end of the configure (cmake/ImluiSkins.cmake) names one
# that didn't, and so does this, for a program it can't see (linked through a generator expression): imlui's link
# interface names a target that doesn't exist when the program being linked hasn't set IMLUI_SKINS_CHOSEN, so the
# generate step fails with that target's name instead of the link failing on an undefined linkedSkins().
# $<TARGET_PROPERTY:IMLUI_SKINS_CHOSEN> in a link interface is the property of the program being linked. Only for a
# program: a static library that links imlui (imlui_testing, an app's own) is checked as part of the program it ends
# up in.
_imlui_set_core_target(imlui)
set(is_program "$<IN_LIST:$<TARGET_PROPERTY:TYPE>,EXECUTABLE$<SEMICOLON>SHARED_LIBRARY$<SEMICOLON>MODULE_LIBRARY>")
set(no_skins_chosen "$<AND:${is_program},$<NOT:$<BOOL:$<TARGET_PROPERTY:IMLUI_SKINS_CHOSEN>>>>")
set(no_skins_error "$<${no_skins_chosen}:$<TARGET_PROPERTY:imlui_no_skins_chosen_see_imlui_set_skins,TYPE>>")
target_link_libraries(imlui INTERFACE "$<BUILD_INTERFACE:${no_skins_error}>")
if(IMLUI_INSTALL)
    target_link_libraries(imlui_core INTERFACE "$<INSTALL_INTERFACE:${no_skins_error}>")
endif()

# ------------------------------------------------------------------ UI test support (imlui_testing, imlui::testing)
# A library of its own with its own files (testing/CMakeLists.txt): an app links it only into its UI test executable.
add_subdirectory(testing)
