# The icon packs imlui ships, add-ons (cmake/ImluiSkins.cmake): a program links a pack when a skin it chooses draws
# with it or its build adds it (imlui_add_app's SKINS and ICONS, imlui_set_skins; every program does by default).
# Included by src/CMakeLists.txt with add_subdirectory, after imlui_core and before the add-on skins, which name their
# pack. Each pack has a folder here (material/, fluent/) and, as the Fluent skin (src/imlui/skin/fluent/CMakeLists.txt),
# these targets, <name> being the pack's name:
#
#   imlui_icons_<name>_core  the modules (every *.cppm in its folder, imlui.icons.<name>.*), linking imlui_core
#   imlui_icons_<name>       what a program that links the pack links in the build tree, with the alias
#                            imlui::icons_<name>: its files (<name>/resources.lua: the font, its codepoints and its
#                            license at imlui:/fonts/, the generated module imlui.embedded.imlui_icons_<name>, private)
#                            and <name>/linked.cpp (the pack's description, packages() and mount()), linking
#                            imlui_icons_<name>_core
#   imlui_icons_<name>_files_install  with IMLUI_INSTALL=ON: the same, always embedded and without source folders,
#                            installed as imlui::icons_<name>_files
#
#   material  Material Icons Round (Apache 2.0), by its own names. The Material skin's pack.
#   fluent    the bundled subset of Fluent UI System Icons (MIT), by its own names: the icons the Fluent skin draws and
#             a set of common ones for apps (tools/fonts/subset_fluent_icons.py). The Fluent skin's pack.
#
# An installed package exports imlui_icons_<name>_core as imlui::icons_<name>, which links imlui::icons_<name>_files.

# The archives go where imlui.pak goes (see the Fluent skin's CMakeLists.txt): only for this directory's targets.
if(NOT CMAKE_RUNTIME_OUTPUT_DIRECTORY)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/src)
endif()

# The files target <target> of pack <name> (as _imlui_add_fluent_files does for the skin).
function(_imlui_add_icon_pack_files name target embed dev_paths)
    add_library(${target} STATIC)
    target_sources(${target} PRIVATE ${name}/linked.cpp)
    imlui_set_warnings(${target})
    imlui_set_hardening(${target})
    imlui_add_resources(${target} ${name}/resources.lua NAME imlui_icons_${name} EMBED ${embed} DEV_PATHS ${dev_paths}
                        PRIVATE)
endfunction()

# Pack <name>'s targets, declared to imlui_set_skins as <name> (module imlui.icons.<name>.linked, entry
# imlui::<name>_icons::linkedIconPack).
function(_imlui_add_builtin_icon_pack name)
    set(core imlui_icons_${name}_core)
    add_library(${core} STATIC)
    file(GLOB modules CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/${name}/*.cppm)
    # BASE_DIRS src/: the modules keep src/'s layout when installed (imlui/icons/<name>/...), next to the library's.
    target_sources(${core} PUBLIC FILE_SET CXX_MODULES BASE_DIRS ${PROJECT_SOURCE_DIR}/src FILES ${modules})
    target_link_libraries(${core} PUBLIC imlui_core)
    target_compile_features(${core} PUBLIC cxx_std_23)
    imlui_set_warnings(${core})
    imlui_set_hardening(${core})

    set(files imlui_icons_${name})
    _imlui_add_icon_pack_files(${name} ${files} ${IMLUI_EMBED_RESOURCES} ${IMLUI_DEV_PATHS})
    target_link_libraries(${files} PUBLIC ${core})
    add_library(imlui::icons_${name} ALIAS ${files})
    imlui_add_icon_pack(${name} TARGET ${files} MODULE imlui.icons.${name}.linked
                                ENTRY imlui::${name}_icons::linkedIconPack)

    # Built only for a program that links the pack (the default links both): a build whose programs all leave a pack
    # out neither compiles it nor writes its archive. An install builds the modules (it installs them).
    set_target_properties(${files} PROPERTIES EXCLUDE_FROM_ALL ON)
    if(TARGET imlui_resources_pak_imlui_icons_${name}) # a packed build's archive (ImluiResources.cmake)
        set_target_properties(imlui_resources_pak_imlui_icons_${name} PROPERTIES EXCLUDE_FROM_ALL ON)
    endif()
    if(NOT IMLUI_INSTALL)
        set_target_properties(${core} PROPERTIES EXCLUDE_FROM_ALL ON)
        return()
    endif()
    set(install imlui_icons_${name}_files_install)
    _imlui_add_icon_pack_files(${name} ${install} ON OFF)
    # PRIVATE, as imlui_files_install's link to imlui_core: the imported targets link each other.
    target_link_libraries(${install} PRIVATE ${core})
    set_target_properties(${install} PROPERTIES EXPORT_NAME icons_${name}_files OUTPUT_NAME imlui_icons_${name}_files)
    set_target_properties(${core} PROPERTIES EXPORT_NAME icons_${name})
    target_link_libraries(${core} INTERFACE $<INSTALL_INTERFACE:imlui::icons_${name}_files>)
    # Here: CMake records where a module file set is installed only from install rules in the target's own directory.
    install(TARGETS ${core} ${install} EXPORT imluiTargets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        FILE_SET CXX_MODULES DESTINATION ${IMLUI_INSTALL_MODULEDIR}
    )
endfunction()

_imlui_add_builtin_icon_pack(material)
_imlui_add_builtin_icon_pack(fluent)
