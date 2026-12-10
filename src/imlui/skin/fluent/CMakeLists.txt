# The Fluent skin, an add-on (cmake/ImluiSkins.cmake): a program links it only when it chooses it (imlui_add_app's
# SKINS, imlui_set_skins; every program does by default). Included by src/CMakeLists.txt with add_subdirectory, after
# imlui_core; paths here are relative to this folder. Its targets mirror the library's own (src/CMakeLists.txt):
#
#   imlui_skin_fluent_core  the modules (every *.cppm here, imlui.skin.fluent.*), linking imlui_core
#   imlui_skin_fluent       what a program that chooses Fluent links in the build tree, with the alias
#                           imlui::skin_fluent: its files (resources.lua: Selawik at imlui:/fonts/, the generated
#                           module imlui.embedded.imlui_skin_fluent, private) and
#                           linked.cpp (fluent::addSkin(), packages(), mount()), linking imlui_skin_fluent_core
#   imlui_skin_fluent_files_install  with IMLUI_INSTALL=ON: the same, always embedded and without source folders,
#                           installed as imlui::skin_fluent_files
#
# An installed package exports imlui_skin_fluent_core as imlui::skin_fluent (an imported target must hold the modules
# itself, for CMake to build their BMIs), which links imlui::skin_fluent_files, as imlui::imlui links
# imlui::imlui_files.

# ------------------------------------------------------------------ the modules
add_library(imlui_skin_fluent_core STATIC)
file(GLOB fluent_modules CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*.cppm)
# BASE_DIRS src/: the modules keep src/'s layout when installed (imlui/skin/fluent/...), next to the library's.
target_sources(imlui_skin_fluent_core
    PUBLIC
        FILE_SET CXX_MODULES
        BASE_DIRS ${PROJECT_SOURCE_DIR}/src
        FILES ${fluent_modules}
)
# ext::imgui: the modules import the imgui wrapper, whose headers imlui_core links privately (as imlui_testing does).
target_link_libraries(imlui_skin_fluent_core PUBLIC imlui_core PRIVATE ext::imgui)
target_compile_features(imlui_skin_fluent_core PUBLIC cxx_std_23)
imlui_set_warnings(imlui_skin_fluent_core)
imlui_set_hardening(imlui_skin_fluent_core)

# ------------------------------------------------------------------ its files: imlui_skin_fluent
# As the library's files (_imlui_add_library_files in src/CMakeLists.txt): the build tree's variant follows
# IMLUI_EMBED_RESOURCES and IMLUI_DEV_PATHS (a packed build writes imlui_skin_fluent.pak next to the executables, which
# an Android app's APK carries when it chooses Fluent), an install's is always embedded, without source folders.
# The archive goes where imlui.pak goes: the runtime output folder, else src/'s binary folder (a parent project that
# sets no CMAKE_RUNTIME_OUTPUT_DIRECTORY), not this folder's. Only for this directory's targets: static libraries,
# which have no runtime output of their own.
if(NOT CMAKE_RUNTIME_OUTPUT_DIRECTORY)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/src)
endif()
function(_imlui_add_fluent_files target embed dev_paths)
    add_library(${target} STATIC)
    target_sources(${target} PRIVATE linked.cpp)
    imlui_set_warnings(${target})
    imlui_set_hardening(${target})
    imlui_add_resources(${target} resources.lua NAME imlui_skin_fluent EMBED ${embed} DEV_PATHS ${dev_paths} PRIVATE)
endfunction()

_imlui_add_fluent_files(imlui_skin_fluent ${IMLUI_EMBED_RESOURCES} ${IMLUI_DEV_PATHS})
target_link_libraries(imlui_skin_fluent PUBLIC imlui_skin_fluent_core)
add_library(imlui::skin_fluent ALIAS imlui_skin_fluent)
# ICONS fluent: it draws with the icon pack "fluent" (src/imlui/icons/CMakeLists.txt), linked with it.
imlui_add_skin(fluent TARGET imlui_skin_fluent MODULE imlui.skin.fluent.linked ENTRY imlui::fluent::linkedSkin
                      ICONS fluent)

# Built only for a program that links Fluent (the default, imlui_set_skins with `fluent` or `all`): `all` builds none
# of it otherwise, so a build whose programs are all Material-only neither compiles Fluent nor writes its archive. An
# install builds the modules (it installs them).
set_target_properties(imlui_skin_fluent PROPERTIES EXCLUDE_FROM_ALL ON)
if(TARGET imlui_resources_pak_imlui_skin_fluent) # a packed build's archive (ImluiResources.cmake)
    set_target_properties(imlui_resources_pak_imlui_skin_fluent PROPERTIES EXCLUDE_FROM_ALL ON)
endif()
if(NOT IMLUI_INSTALL)
    set_target_properties(imlui_skin_fluent_core PROPERTIES EXCLUDE_FROM_ALL ON)
endif()

if(IMLUI_INSTALL)
    _imlui_add_fluent_files(imlui_skin_fluent_files_install ON OFF)
    # PRIVATE, as imlui_files_install's link to imlui_core: the imported targets link each other.
    target_link_libraries(imlui_skin_fluent_files_install PRIVATE imlui_skin_fluent_core)
    set_target_properties(imlui_skin_fluent_files_install PROPERTIES EXPORT_NAME skin_fluent_files
                                                                     OUTPUT_NAME imlui_skin_fluent_files)
    set_target_properties(imlui_skin_fluent_core PROPERTIES EXPORT_NAME skin_fluent)
    target_link_libraries(imlui_skin_fluent_core INTERFACE $<INSTALL_INTERFACE:imlui::skin_fluent_files>)
    # Here: CMake records where a module file set is installed only from install rules in the target's own directory.
    install(TARGETS imlui_skin_fluent_core imlui_skin_fluent_files_install EXPORT imluiTargets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        FILE_SET CXX_MODULES DESTINATION ${IMLUI_INSTALL_MODULEDIR}
    )
endif()
