# Packing resource files into an executable (imlui_add_resources) or a .pak archive (imlui_add_pak), as a resource
# manifest lists them. The tools that do the work are imlui::imlui_rc and imlui::imlui_pack: built from tools/ when
# imlui is a subproject (add_subdirectory, FetchContent; aliases of imlui_rc and imlui_pack), imported executables of
# an installed package (find_package), or imported executables from IMLUI_HOST_TOOLS_DIR (below), which a
# cross-compiling build needs. See docs/architecture.md, "Resource manifests" and "Embedding and archives".
# imlui's CMakeLists.txt includes this file, and so does the installed package's imluiConfig.cmake, so an app calls
# these functions after add_subdirectory / FetchContent_MakeAvailable / find_package, on its own targets and manifests
# (relative paths are relative to the calling CMakeLists.txt). The options below are defined here for the same reason:
# they exist in the app's build in every mode.
#
#   imlui_add_resources(<target> <manifest> [NAME <name>] [EMBED ON|OFF] [DEV_PATHS ON|OFF] [PACK ON|OFF]
#                       [PRIVATE])
#
#     Embeds the files of <manifest> (a Lua file, by convention resources.lua; a relative path is relative to the
#     current source dir) into <target>. Generates the module `imlui.embedded.<name>` (into the build tree) and adds
#     it to <target>; it exports `imlui::embedded::<name>::packages()`, the std::vector<imlui::ResourcePackage> to
#     pass to defaultConfig(): one per group of the manifest, with its files, its mount point and, when
#     IMLUI_DEV_PATHS is ON, the group's absolute base folder, which defaultConfig() mounts over the embedded copy
#     (hot reload; "" with IMLUI_DEV_PATHS=OFF). Also `mount(imlui::Resources&)`, which mounts them all.
#       NAME   the module and namespace name: lowercase letters, digits, `_` (default: the manifest's folder name,
#              made so)
#       EMBED  whether to embed the files (default: the option IMLUI_EMBED_RESOURCES, which is OFF in dev builds).
#              OFF generates the same module without the files: each package has only its mount point and its
#              source folder (`files` is null), defaultConfig() mounts the source folder, and `mount()` mounts the
#              source folders. The module then depends on the manifest only, so editing, adding or removing a
#              resource file needs no build. OFF needs DEV_PATHS ON.
#       DEV_PATHS  whether the embedded packages name their source folders (default: the option IMLUI_DEV_PATHS).
#              imlui's install embeds its own files with DEV_PATHS OFF (src/CMakeLists.txt).
#       PACK   when not embedding, whether to write the files to the archive <name>.pak next to the executables, as
#              imlui_add_pak does (default: the option IMLUI_PACK_RESOURCES). With DEV_PATHS OFF the module then has
#              only the mount points (`files` null, no source folder): defaultConfig() mounts the archive with the
#              other *.pak there, and reports a package no archive provides; `mount()` mounts the archive. Several
#              targets may pack one manifest under one name. The archive is added to <target>'s property IMLUI_PAKS:
#              an Android app's (imlui_add_app) go into its APK's assets/, with the library's, where defaultConfig()
#              and `mount()` look for them there.
#       PRIVATE    for a library <target>: the module is private to it (a PRIVATE file set: not importable by what
#              links <target>, not installed). An executable's always is.
#     The generated files go to <current binary dir>/imlui_resources/<target>/, so two targets may each generate a
#     module of the same name (the library's own imlui.embedded.imlui has a dev and an install variant).
#     When embedding, imlui_rc writes a dependency file listing the manifest, every embedded file and every folder it
#     scanned for the manifest's patterns, and the target imlui_resources_<target>_<name>_list compares the manifest's
#     file list on every build, so editing the manifest or a file, or adding or removing a file in a scanned folder,
#     re-embeds; nothing is globbed at configure time. Each file is stored zstd-compressed when that saves at least
#     10 % (text, fonts), as is otherwise (PNG, JPEG, small files), unless the manifest's `compress` says otherwise,
#     and decompressed on first read.
#     On Windows, an executable <target> also gets its file icon (Explorer, a pinned task bar button): imlui's own,
#     unless imlui_add_app's ICON or imlui_set_app_icon says otherwise. The window's icon is the root's `icon` prop, at
#     run time.
#
#   imlui_set_app_icon(<target> <file.ico>|NONE)
#
#     The icon compiled into executable <target> on Windows (an .ico; a relative path is relative to the current
#     source dir) instead of imlui's own; NONE compiles none in (for an app whose own .rc has an icon). Called before
#     or after imlui_add_resources. Elsewhere it does nothing: macOS bundles and Linux .desktop files carry their
#     icon outside the executable.
#
#   imlui_add_pak(<name> <manifest> [OUTPUT <file>])
#
#     Adds the target <name> (built by `all`) that writes a .pak archive with the files of <manifest>, encoded the
#     same way and tracked the same way (dependency file, file list target <name>_list). The groups of the manifest
#     must share a prefix: the archive is mounted at the deepest folder holding all their mount points. OUTPUT
#     defaults to <name>.pak in the runtime output folder (CMAKE_RUNTIME_OUTPUT_DIRECTORY, else the current binary
#     dir; with a multi-config generator its <config> subfolder, where the executables go), where defaultConfig()
#     mounts every *.pak it finds next to the executable, at the mount point stored in the archive. OUTPUT may use
#     generator expressions ($<CONFIG>).
include_guard(GLOBAL)

# The executable icon imlui_add_resources compiles in by default: next to this file in an installed package
# (ImluiInstall.cmake), the source art's folder in imlui's tree. A global property: the functions run in the app's
# directories, which don't see this file's variables.
if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/imlui_icon.ico")
    set_property(GLOBAL PROPERTY IMLUI_DEFAULT_APP_ICON ${CMAKE_CURRENT_LIST_DIR}/imlui_icon.ico)
else()
    cmake_path(SET _imlui_icon NORMALIZE ${CMAKE_CURRENT_LIST_DIR}/../src/resources/icon/icon.ico)
    set_property(GLOBAL PROPERTY IMLUI_DEFAULT_APP_ICON ${_imlui_icon})
    unset(_imlui_icon)
endif()
# The .rc that carries it is compiled by the RC language, which the calling directory can't enable from inside a
# function (enable_language wants file scope): enabled here, at the include, which is file scope.
if(WIN32)
    enable_language(RC)
endif()

# The tools run on the build machine. A cross-compiling build (Android) makes binaries for another one, so it can't
# build them with its own toolchain: it runs copies built for the build machine instead, as imported executables under
# the usual names, and imlui's tools/ then builds none. They come from the folder IMLUI_HOST_TOOLS_DIR names (the bin/
# of a native build of imlui, or of an install), or, when it's empty and this file is in imlui's source tree (a
# subproject), from a native build of imlui's tools that the build makes itself: an ExternalProject (target
# imlui_host_tools) configured with IMLUI_HOST_C_COMPILER / IMLUI_HOST_CXX_COMPILER (clang and clang++ from PATH) in
# IMLUI_HOST_TOOLS_BUILD_DIR (default <build>/imlui_host_tools; builds of several ABIs may share one, if they don't
# run at once), Release, built on the first build and kept up to date by later ones. An installed package that has
# the tools defines them first (imluiTargets.cmake), and they win: an install only carries them when it was built
# natively; a cross-compiled install has no source to build them from, so it needs IMLUI_HOST_TOOLS_DIR.
# IMLUI_HOST_TOOLS_DIR works without cross-compiling too, to share one set of tools between build trees. GLOBAL: the
# helpers run in the app's directories, which may be siblings of this one.
set(IMLUI_HOST_TOOLS_DIR "" CACHE PATH
    "Folder with imlui_rc and imlui_pack built for the build machine (cross-compiling: default, imlui builds them)")
if(NOT TARGET imlui::imlui_rc AND (IMLUI_HOST_TOOLS_DIR OR CMAKE_CROSSCOMPILING))
    set(_imlui_tools_dir ${IMLUI_HOST_TOOLS_DIR})
    if(NOT _imlui_tools_dir)
        cmake_path(GET CMAKE_CURRENT_LIST_DIR PARENT_PATH _imlui_source)
        if(NOT EXISTS "${_imlui_source}/tools/rc.cpp")
            message(FATAL_ERROR "imlui: cross-compiling needs imlui_rc and imlui_pack built for this machine (they "
                                "run during the build), and an installed imlui has no source to build them from. "
                                "Install imlui natively too, or build them in imlui's checkout (`cmake --preset "
                                "clang-release`, `cmake --build build/clang-release --target imlui_rc imlui_pack`), "
                                "and set -DIMLUI_HOST_TOOLS_DIR=<that bin folder>.")
        endif()
        set(IMLUI_HOST_C_COMPILER clang CACHE STRING "The build machine's C compiler, for imlui's resource tools")
        set(IMLUI_HOST_CXX_COMPILER clang++ CACHE STRING
            "The build machine's C++ compiler, for imlui's resource tools")
        set(IMLUI_HOST_TOOLS_BUILD_DIR ${CMAKE_BINARY_DIR}/imlui_host_tools CACHE PATH
            "Where imlui builds its resource tools for the build machine when cross-compiling")
        # imlui's CMAKE_RUNTIME_OUTPUT_DIRECTORY at the top level.
        set(_imlui_tools_dir ${IMLUI_HOST_TOOLS_BUILD_DIR}/bin)
        include(ExternalProject)
        # CMAKE_TOOLCHAIN_FILE empty: the environment variable of that name would make it a cross build too.
        # BUILD_ALWAYS: Ninja's no-op build of the tools, so a change to their sources rebuilds them; the byproducts
        # are the files the custom commands that run them depend on, which orders them after it.
        ExternalProject_Add(imlui_host_tools
            SOURCE_DIR ${_imlui_source}
            BINARY_DIR ${IMLUI_HOST_TOOLS_BUILD_DIR}
            PREFIX ${CMAKE_BINARY_DIR}/imlui_host_tools_ep
            CMAKE_ARGS -DCMAKE_TOOLCHAIN_FILE= -DCMAKE_C_COMPILER=${IMLUI_HOST_C_COMPILER}
                       -DCMAKE_CXX_COMPILER=${IMLUI_HOST_CXX_COMPILER} -DCMAKE_BUILD_TYPE=Release
                       -DIMLUI_BUILD_TESTS=OFF -DIMLUI_INSTALL=OFF -DIMLUI_DEV_PATHS_RELEASE_OK=ON
            BUILD_COMMAND ${CMAKE_COMMAND} --build <BINARY_DIR> --target imlui_rc imlui_pack
            INSTALL_COMMAND ""
            BUILD_ALWAYS ON
            BUILD_BYPRODUCTS ${_imlui_tools_dir}/imlui_rc${CMAKE_HOST_EXECUTABLE_SUFFIX}
                             ${_imlui_tools_dir}/imlui_pack${CMAKE_HOST_EXECUTABLE_SUFFIX}
            EXCLUDE_FROM_ALL ON
            USES_TERMINAL_BUILD ON
        )
        unset(_imlui_source)
    endif()
    foreach(_imlui_tool imlui_rc imlui_pack)
        set(_imlui_tool_path ${_imlui_tools_dir}/${_imlui_tool}${CMAKE_HOST_EXECUTABLE_SUFFIX})
        if(IMLUI_HOST_TOOLS_DIR AND NOT EXISTS "${_imlui_tool_path}")
            message(FATAL_ERROR "imlui: IMLUI_HOST_TOOLS_DIR has no ${_imlui_tool}${CMAKE_HOST_EXECUTABLE_SUFFIX} "
                                "(${_imlui_tool_path}): build it natively first")
        endif()
        add_executable(imlui::${_imlui_tool} IMPORTED GLOBAL)
        # No emulator: these are build-machine executables, even where the app's own would need one.
        set_target_properties(imlui::${_imlui_tool} PROPERTIES IMPORTED_LOCATION ${_imlui_tool_path}
                                                               CROSSCOMPILING_EMULATOR "")
    endforeach()
    unset(_imlui_tool)
    unset(_imlui_tool_path)
    unset(_imlui_tools_dir)
endif()

# Dev builds bake each embedded block's source folder into it (imlui_add_resources), and defaultConfig() mounts those
# folders over the embedded copies, so editing an app's scripts hot-reloads. OFF for a release: no source paths.
# OFF by default when cross-compiling: the target machine (an Android device) has no source tree.
if(CMAKE_CROSSCOMPILING)
    set(_imlui_dev_paths_default OFF)
else()
    set(_imlui_dev_paths_default ON)
endif()
option(IMLUI_DEV_PATHS "Mount the source folders of embedded files over them (hot reload while editing)"
       ${_imlui_dev_paths_default})
unset(_imlui_dev_paths_default)
# Whether imlui_add_resources ships the files as .pak archives next to the executables instead of embedding them
# (unless a call says PACK ON|OFF): a smaller executable, and the files can be replaced without relinking it.
option(IMLUI_PACK_RESOURCES
       "Write the files of resource manifests to .pak archives next to the executables instead of embedding them" OFF)
# Whether imlui_add_resources embeds the files (unless a call says EMBED ON|OFF). Dev builds don't by default: they
# load the files from the source folders anyway, so editing a Lua file, an image or a font needs no build at all.
# Packed builds don't either: the archives hold them. Otherwise the source folders are the only copy, so OFF needs
# IMLUI_DEV_PATHS=ON.
if(IMLUI_DEV_PATHS OR IMLUI_PACK_RESOURCES)
    set(_imlui_embed_default OFF)
else()
    set(_imlui_embed_default ON)
endif()
option(IMLUI_EMBED_RESOURCES
       "Embed the files of resource manifests (default: OFF with IMLUI_DEV_PATHS or IMLUI_PACK_RESOURCES, else ON)"
       ${_imlui_embed_default})
unset(_imlui_embed_default)
# The default stays ON for every build type (a Release build you test locally still hot-reloads), so a plain Release
# configure gets a dev build: nothing embedded, and the absolute source folders baked into the executable. Say so,
# since that is rarely what a Release meant. A build that wants dev paths in Release on purpose (the `clang-release`
# preset: optimization surfaces other warnings, not a shipped build) sets IMLUI_DEV_PATHS_RELEASE_OK to silence it.
# Multi-config generators have no CMAKE_BUILD_TYPE: they pick the configuration at build time, so there's nothing to
# check here.
option(IMLUI_DEV_PATHS_RELEASE_OK "Don't warn about IMLUI_DEV_PATHS=ON in a Release or MinSizeRel build" OFF)
if(IMLUI_DEV_PATHS AND NOT IMLUI_DEV_PATHS_RELEASE_OK AND CMAKE_BUILD_TYPE MATCHES "^(Release|MinSizeRel)$")
    message(WARNING "IMLUI_DEV_PATHS is ON in a ${CMAKE_BUILD_TYPE} build: resources are loaded from the source "
                    "folders (not embedded) and their absolute paths are baked into the executables. For a build you "
                    "ship, configure with -DIMLUI_DEV_PATHS=OFF (imlui's `clang-ship` preset does). To keep dev paths "
                    "in this build on purpose, set -DIMLUI_DEV_PATHS_RELEASE_OK=ON.")
endif()
if(IMLUI_EMBED_RESOURCES AND IMLUI_PACK_RESOURCES)
    message(FATAL_ERROR "IMLUI_EMBED_RESOURCES and IMLUI_PACK_RESOURCES are both ON: the files are shipped one way. "
                        "For .pak archives, set -DIMLUI_EMBED_RESOURCES=OFF (imlui's `clang-pak` preset does).")
endif()
if(NOT IMLUI_EMBED_RESOURCES AND NOT IMLUI_DEV_PATHS AND NOT IMLUI_PACK_RESOURCES)
    message(FATAL_ERROR "IMLUI_EMBED_RESOURCES=OFF needs IMLUI_DEV_PATHS=ON or IMLUI_PACK_RESOURCES=ON: without the "
                        "embedded files, the source folders or the archives an executable would have no resources. "
                        "For a build you ship, set -DIMLUI_DEV_PATHS=OFF and either -DIMLUI_EMBED_RESOURCES=ON (a "
                        "fresh build folder gets ON by default) or -DIMLUI_PACK_RESOURCES=ON.")
endif()

# The absolute path of manifest argument <manifest> (relative to the current source dir), in <out>.
function(_imlui_manifest_path out caller manifest)
    if(NOT manifest)
        message(FATAL_ERROR "${caller}: the manifest file is required")
    endif()
    cmake_path(ABSOLUTE_PATH manifest BASE_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} NORMALIZE OUTPUT_VARIABLE path)
    if(NOT EXISTS "${path}")
        message(FATAL_ERROR "${caller}: manifest '${path}' doesn't exist")
    endif()
    set(${out} ${path} PARENT_SCOPE)
endfunction()

# Adds the target <target>, run on every build, that writes the file list of <manifest> to <file> when it changed
# (`imlui_rc --list`), and sets <out> to <file>, an input for the command that packs the manifest. The dependency file
# lists the scanned folders too, but Ninja on Windows can miss a file added to one: it reads folder times from the
# parent folder's listing, which NTFS updates lazily. Comparing the listing is cheap (no file is read).
function(_imlui_manifest_listing out manifest file target)
    add_custom_target(${target}
        COMMAND imlui::imlui_rc --list ${manifest} ${file}
        BYPRODUCTS ${file}
        COMMENT "Checking the file list of ${manifest}"
        VERBATIM
    )
    # A target runs an imported tool without depending on its build (the custom commands depend on its file).
    if(TARGET imlui_host_tools)
        add_dependencies(${target} imlui_host_tools)
    endif()
    set(${out} ${file} PARENT_SCOPE)
endfunction()

function(imlui_add_resources target manifest)
    cmake_parse_arguments(PARSE_ARGV 2 arg "PRIVATE" "NAME;EMBED;DEV_PATHS;PACK" "")
    if(arg_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "imlui_add_resources(${target}): unknown arguments ${arg_UNPARSED_ARGUMENTS}")
    endif()
    _imlui_manifest_path(manifest "imlui_add_resources(${target})" "${manifest}")
    set(name ${arg_NAME})
    if(NOT name)
        cmake_path(GET manifest PARENT_PATH folder)
        cmake_path(GET folder FILENAME name)
        string(TOLOWER "${name}" name)
        string(REGEX REPLACE "[^a-z0-9_]" "_" name "${name}")
    endif()
    if(NOT name MATCHES "^[a-z][a-z0-9_]*$")
        message(FATAL_ERROR "imlui_add_resources(${target}): NAME '${name}' must be lowercase letters, digits and _")
    endif()
    set(embed ${IMLUI_EMBED_RESOURCES})
    if(DEFINED arg_EMBED)
        set(embed ${arg_EMBED})
    endif()
    set(dev_paths ${IMLUI_DEV_PATHS})
    if(DEFINED arg_DEV_PATHS)
        set(dev_paths ${arg_DEV_PATHS})
    endif()
    # Packed only when not embedded: a call that embeds (imlui's install, EMBED ON) carries its files itself.
    set(pack ${IMLUI_PACK_RESOURCES})
    if(DEFINED arg_PACK)
        set(pack ${arg_PACK})
    endif()
    if(embed)
        set(pack OFF)
    endif()
    if(NOT embed AND NOT dev_paths AND NOT pack)
        message(FATAL_ERROR "imlui_add_resources(${target}): EMBED OFF needs DEV_PATHS ON or PACK ON (the source "
                            "folders would be the only copy of the files)")
    endif()

    set(dir ${CMAKE_CURRENT_BINARY_DIR}/imlui_resources/${target})
    if(pack)
        _imlui_add_packed_resources(${target} ${manifest} ${name})
    endif()
    if(pack AND NOT dev_paths)
        # Only the mount points: the files are in <name>.pak next to the executables.
        add_custom_command(
            OUTPUT ${dir}/${name}.cppm
            COMMAND imlui::imlui_rc --packed ${manifest} ${name} ${dir}
            DEPENDS imlui::imlui_rc ${manifest}
            COMMENT "Listing the mount points of ${manifest} (imlui.embedded.${name}, packed into ${name}.pak)"
            VERBATIM
        )
    elseif(embed)
        # Dev builds bake each group's base folder into the generated module (ResourcePackage::sourceDir):
        # defaultConfig() mounts it over the embedded copy, so editing a file hot-reloads.
        set(flags)
        if(dev_paths)
            set(flags --dev-paths)
        endif()
        _imlui_manifest_listing(listing ${manifest} ${dir}/${name}.files imlui_resources_${target}_${name}_list)
        add_custom_command(
            OUTPUT ${dir}/${name}.cppm ${dir}/${name}.bin
            COMMAND imlui::imlui_rc ${flags} ${manifest} ${name} ${dir}
            DEPENDS imlui::imlui_rc ${manifest} ${listing}
            DEPFILE ${dir}/${name}.d
            COMMENT "Embedding ${manifest} (imlui.embedded.${name})"
            VERBATIM
        )
    else()
        # Only the mount points and source folders: regenerated when the manifest changes, never for its files.
        add_custom_command(
            OUTPUT ${dir}/${name}.cppm
            COMMAND imlui::imlui_rc --source-dirs ${manifest} ${name} ${dir}
            DEPENDS imlui::imlui_rc ${manifest}
            COMMENT "Listing the source folders of ${manifest} (imlui.embedded.${name}, not embedded)"
            VERBATIM
        )
    endif()
    # A library's embedded module is part of its interface (the tests import imlui.embedded.imlui) unless PRIVATE; an
    # executable's file sets must be private.
    get_target_property(type ${target} TYPE)
    set(scope PUBLIC)
    if(type STREQUAL "EXECUTABLE" OR arg_PRIVATE)
        set(scope PRIVATE)
    endif()
    target_sources(${target} ${scope} FILE_SET imlui_resources_${name} TYPE CXX_MODULES BASE_DIRS ${dir}
                   FILES ${dir}/${name}.cppm)
    if(WIN32 AND type STREQUAL "EXECUTABLE")
        _imlui_app_icon(${target})
    endif()
    # An app's scripts, checked for the features its program doesn't link (cmake/ImluiFeatures.cmake), at the end of
    # this directory, when its features are chosen. Not imlui's own build: its tests' scripts use every feature.
    if(NOT PROJECT_NAME STREQUAL "imlui" AND COMMAND _imlui_feature_check)
        cmake_language(EVAL CODE "cmake_language(DEFER CALL _imlui_feature_check [[${target}]] [[${manifest}]] \
                                   [[${name}]] [[${dir}]])")
    endif()
endfunction()

# Adds to executable <target> (once) a generated .rc with its icon: the target's IMLUI_APP_ICON (imlui_set_app_icon),
# else imlui's. The path is a generator expression, so imlui_set_app_icon may come before or after. Icon id 1: the
# lowest id, the one Explorer shows; an app .rc with an icon of the same id fails to link (duplicate resource),
# which imlui_set_app_icon(<target> NONE) settles.
function(_imlui_app_icon target)
    get_target_property(done ${target} _IMLUI_APP_ICON_RC)
    if(done)
        return()
    endif()
    set(rc ${CMAKE_CURRENT_BINARY_DIR}/imlui_resources/${target}/app_icon.rc)
    get_property(default GLOBAL PROPERTY IMLUI_DEFAULT_APP_ICON)
    set(icon "$<TARGET_PROPERTY:${target},IMLUI_APP_ICON>")
    set(path "$<IF:$<BOOL:${icon}>,${icon},${default}>")
    set(wanted "$<NOT:$<STREQUAL:${icon},NONE>>")
    file(GENERATE OUTPUT ${rc} CONTENT
         "// Generated by imlui_add_resources: the executable's icon (imlui_set_app_icon).
$<${wanted}:1 ICON \"${path}\"
>")
    target_sources(${target} PRIVATE ${rc})
    set_target_properties(${target} PROPERTIES _IMLUI_APP_ICON_RC ${rc})
    _imlui_app_icon_depends(${target})
endfunction()

# The resource compiler may not report the .ico as a dependency: a changed icon recompiles the .rc through
# OBJECT_DEPENDS, which takes no generator expressions, so it is set again whenever the icon changes.
function(_imlui_app_icon_depends target)
    get_target_property(rc ${target} _IMLUI_APP_ICON_RC)
    if(NOT rc)
        return()
    endif()
    get_target_property(icon ${target} IMLUI_APP_ICON)
    if(NOT icon)
        get_property(icon GLOBAL PROPERTY IMLUI_DEFAULT_APP_ICON)
    elseif(icon STREQUAL "NONE")
        set(icon "")
    endif()
    set_source_files_properties(${rc} TARGET_DIRECTORY ${target} PROPERTIES OBJECT_DEPENDS "${icon}")
endfunction()

function(imlui_set_app_icon target icon)
    if(NOT icon STREQUAL "NONE")
        cmake_path(ABSOLUTE_PATH icon BASE_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} NORMALIZE)
        if(NOT EXISTS "${icon}")
            message(FATAL_ERROR "imlui_set_app_icon(${target}): ${icon} doesn't exist")
        endif()
    endif()
    set_target_properties(${target} PROPERTIES IMLUI_APP_ICON "${icon}")
    _imlui_app_icon_depends(${target})
endfunction()

# The folder the executables go to, in <out>: the runtime output folder, else the current binary dir. A
# multi-config generator puts them in a folder per configuration under it, unless that already names the
# configuration with a generator expression.
function(_imlui_executables_folder out)
    set(folder ${CMAKE_CURRENT_BINARY_DIR})
    if(CMAKE_RUNTIME_OUTPUT_DIRECTORY)
        set(folder ${CMAKE_RUNTIME_OUTPUT_DIRECTORY})
    endif()
    get_property(multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
    if(multi_config AND NOT folder MATCHES [[\$<]])
        string(APPEND folder "/$<CONFIG>")
    endif()
    set(${out} ${folder} PARENT_SCOPE)
endfunction()

# The archive imlui_add_resources writes for <target> in a packed build (IMLUI_PACK_RESOURCES=ON): <name>.pak next to
# the executables, where defaultConfig() and the generated module's mount() look for it. Several targets may pack the
# same manifest under the same name (one archive serves them all); another manifest under a name already packed
# would overwrite it, which is an error. The archive's path is added to <target>'s IMLUI_PAKS, the archives an Android
# app's APK carries in its assets (imlui_add_app: the app's own, and the library's).
function(_imlui_add_packed_resources target manifest name)
    set(pak imlui_resources_pak_${name})
    get_property(packed GLOBAL PROPERTY _IMLUI_PACKED_${name})
    if(NOT packed)
        _imlui_executables_folder(folder)
        imlui_add_pak(${pak} ${manifest} OUTPUT ${folder}/${name}.pak)
        set_property(GLOBAL PROPERTY _IMLUI_PACKED_${name} ${manifest})
        set_property(GLOBAL PROPERTY _IMLUI_PACK_FILE_${name} ${folder}/${name}.pak)
    elseif(NOT packed STREQUAL manifest)
        message(FATAL_ERROR "imlui_add_resources(${target}): ${name}.pak already holds ${packed}; give ${manifest} "
                            "another NAME")
    endif()
    add_dependencies(${target} ${pak})
    get_property(file GLOBAL PROPERTY _IMLUI_PACK_FILE_${name})
    set_property(TARGET ${target} APPEND PROPERTY IMLUI_PAKS ${file})
endfunction()

function(imlui_add_pak name manifest)
    cmake_parse_arguments(PARSE_ARGV 2 arg "" "OUTPUT" "")
    if(arg_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "imlui_add_pak(${name}): unknown arguments ${arg_UNPARSED_ARGUMENTS}")
    endif()
    if(NOT name MATCHES "^[A-Za-z0-9_.-]+$")
        message(FATAL_ERROR "imlui_add_pak(${name}): the name must be a plain file name")
    endif()
    _imlui_manifest_path(manifest "imlui_add_pak(${name})" "${manifest}")
    get_property(multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
    set(output ${arg_OUTPUT})
    if(NOT output)
        _imlui_executables_folder(folder)
        set(output ${folder}/${name}.pak)
    endif()
    cmake_path(ABSOLUTE_PATH output BASE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR} NORMALIZE)
    cmake_path(GET output FILENAME file)
    set(depfile ${CMAKE_CURRENT_BINARY_DIR}/${name}.pak.d)
    if(multi_config)
        set(depfile ${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/${name}.pak.d) # one per configuration, like the output
    endif()
    _imlui_manifest_listing(listing ${manifest} ${CMAKE_CURRENT_BINARY_DIR}/${name}.pak.files ${name}_list)
    add_custom_command(
        OUTPUT ${output}
        COMMAND imlui::imlui_pack --depfile ${depfile} ${output} ${manifest}
        DEPENDS imlui::imlui_pack ${manifest} ${listing}
        DEPFILE ${depfile}
        COMMENT "Packing ${manifest} into ${file}"
        VERBATIM
    )
    add_custom_target(${name} ALL DEPENDS ${output})
endfunction()
