# Which skins and icon packs a program links (docs/theming.md, "Designs" and "Icons"; docs/extending.md, "Adding a
# design" and "Adding an icon pack"). Every skin is a choice of the program's build, Material included: a program
# registers only the skins it names, and the first one it names is its default design (what a theme with no `design`
# draws with). There is no default choice: a program that links imlui and names no skin is a configure error. A skin
# is an add-on, a CMake target with the skin's modules and files, Material's as much as Fluent's, which a program
# links only when it chooses it, so a program that doesn't use a skin carries neither its code nor its fonts. Every
# icon pack is an add-on too: a program links the packs of the skins it chooses and those it adds, so an icon font it
# doesn't draw with neither grows it nor is mounted. imlui finds its own by folder: every src/imlui/skin/<name>/ and
# src/imlui/icons/<name>/ with a CMakeLists.txt is one (src/CMakeLists.txt adds them and keeps them out of the
# library's own modules), whose CMakeLists.txt is one call to imlui_skin or imlui_icon_pack below: the skins material
# (imlui_skin_material, alias imlui::skin_material) and fluent (imlui_skin_fluent, imlui::skin_fluent), the packs
# material and fluent (imlui_icons_material, imlui_icons_fluent). An app or a third party declares its own the same
# way. imlui's CMakeLists.txt includes this file, and so does the installed package's imluiConfig.cmake, which declares
# imlui's skins and packs from imluiAddons.cmake, generated from what imlui's build declared
# (_imlui_write_addons_declarations).
#
# How a program gets its skins and packs, without imlui_core knowing any: imlui.skin.linked declares linkedSkins(), the
# list the skin registry registers at start, and imlui.theme.linked_icons linkedIconPacks(), the packs imlui.theme.icons
# draws with. The build generates their definitions for each program, two implementation units of those modules that
# name the chosen skins' and packs' entries, linked with their targets (imlui_set_skins). So each program links exactly
# one definition of each, and only what it lists; nothing relies on a static initializer that the linker would drop
# from a static library.
#
# A program that links imlui without choosing (a plain add_executable linking imlui::imlui, or a library that links
# it, such as imlui::testing, without imlui_set_skins) is found at the end of the configure step: a deferred check
# walks every executable and shared library of the build, follows the targets each links, and stops the configure
# with an error that names each such program and shows how to choose. imlui::imlui's link interface carries a second
# check, for a program the walk can't see (one linked through a generator expression): a generator expression that
# names a target that doesn't exist, imlui_no_skins_chosen_see_imlui_set_skins, for a program whose IMLUI_SKINS_CHOSEN
# isn't set, so the generate step fails naming it instead of the link failing on an undefined linkedSkins().
#
#   imlui_skin(<name> [DIR <dir>] [ICONS <pack>] [BASE <skin>] [TARGET <target>] [MODULE <module>]
#              [ENTRY <expression>] [RESOURCES <manifest>] [BASE_DIR <dir>] [LINKS <target>...])
#
#     Builds and declares the skin <name> from a folder, by convention, so a skin's CMakeLists.txt is one line
#     (src/imlui/skin/material/CMakeLists.txt: `imlui_skin(material ICONS material)`); an app's own skin names its
#     folder: `imlui_skin(myskin DIR src/myskin ICONS material)`. From the folder <dir> (default: the current source
#     folder; relative to it) it makes
#
#       <target>_core  the modules: every *.cppm in <dir>, linking imlui's modules (and LINKS: the skin it builds on,
#                      `imlui::skin_material` for one that derives from MaterialSkin)
#       <target>       what a program that chooses the skin links: the *.cpp in <dir> (the implementation units that
#                      import its embedded files, linked.cpp) and its files (<dir>/resources.lua, embedded or packed as
#                      the module imlui.embedded.<target> and <target>.pak), linking <target>_core. A skin with
#                      neither is the one target <target>, holding the modules.
#
#     and declares it (imlui_add_skin) with these defaults: TARGET imlui_skin_<name>, MODULE (the module that declares
#     the entry) and ENTRY imlui.skin.<name>.linked and imlui::<name>::linkedSkin for imlui's own skins, <name>.skin and
#     ::<name>::linkedSkin for an app's, RESOURCES resources.lua (when it exists),
#     BASE_DIR the folder the modules' file set is relative to (<dir>; imlui's own: src/, as installed). ICONS as
#     imlui_add_skin's. BASE: the skin it builds on (declared before it; `BASE material` for one that derives from
#     MaterialSkin): its modules link that skin's target, and a feature's look falls back along the chain, its own
#     look, then its base's (and that one's base's...), then the feature's neutral look (docs/extending.md, "BASE
#     skins"). The targets are built only for a program that chooses the skin. imlui's own skins (the folders
#     under src/imlui/skin/ that have a CMakeLists.txt, added by src/CMakeLists.txt) also get the alias
#     imlui::skin_<name> and, with IMLUI_INSTALL, an installed copy (imlui::skin_<name>, with its files embedded, which
#     the installed package declares).
#
#   imlui_icon_pack(<name> [DIR <dir>] [TARGET <target>] [MODULE <module>] [ENTRY <expression>]
#                   [RESOURCES <manifest>] [BASE_DIR <dir>] [LINKS <target>...])
#
#     The same for the icon pack <name> (src/imlui/icons/material/CMakeLists.txt: `imlui_icon_pack(material)`):
#     TARGET imlui_icons_<name>, MODULE imlui.icons.<name>.linked and ENTRY imlui::<name>_icons::linkedIconPack (an
#     imlui::LinkedIconPack) for imlui's own packs, <name>.icons and ::<name>::linkedIconPack for an app's, declared with
#     imlui_add_icon_pack; imlui's own get the alias imlui::icons_<name>.
#
#   The lower-level declarations below (imlui_add_skin, imlui_add_icon_pack) are what imlui_skin and imlui_icon_pack
#   call once the targets exist: a skin or pack built some other way (its own CMake, a prebuilt library) is declared
#   with them directly.
#
#   imlui_add_skin(<name> TARGET <target> MODULE <module> ENTRY <expression> [ICONS <pack>] [BASE <skin>])
#
#     Declares the skin <name> (the name SKINS takes, lowercase letters, digits and _, not `all` nor `none`; by
#     convention the design name it registers): <target> is what a program that chooses it links (its modules and its
#     files), <module> the C++ module that declares its entry, and <expression> the entry, an imlui::LinkedSkin
#     (imlui.skin.linked): its name and the functions that register it (registerSkin(name, design, factory)) and give
#     its resource packages.
#     ICONS: the icon pack it draws with (its design's Design::iconPack), which a program that chooses the skin links
#     too; a pack declared with imlui_add_icon_pack, before or after this call. Without it the skin names no pack and
#     draws with whatever packs the program links; a program whose skins name none and whose ICONS add none is a
#     configure error (its controls would draw every icon as a placeholder). imlui_skin declares imlui's `material`
#     (TARGET imlui_skin_material, MODULE imlui.skin.material.linked, ENTRY imlui::material::linkedSkin, ICONS
#     material) and `fluent` (imlui_skin_fluent, imlui.skin.fluent.linked, imlui::fluent::linkedSkin, ICONS fluent).
#     BASE: the skin it builds on (declared before it), as imlui_skin's: only recorded here (<target> links it itself).
#     A declaration replaces an earlier one of the same name.
#
#   imlui_add_icon_pack(<name> TARGET <target> MODULE <module> ENTRY <expression>)
#
#     Declares the icon pack <name> (the name ICONS takes, lowercase letters, digits and _, not `all`; the pack's
#     IconPack::name, what a qualified icon name "<name>:home" names): <target> is what a program that links it links
#     (its font, codepoints and license as a resource manifest of their own, and the module), <module> the C++ module
#     that declares its entry, and <expression> the entry, an imlui::LinkedIconPack (imlui.theme.linked_icons): its
#     name and the functions that describe it (an imlui::IconPack) and give its resource packages. imlui_icon_pack
#     declares imlui's `material` (TARGET imlui_icons_material, MODULE imlui.icons.material.linked,
#     ENTRY imlui::material_icons::linkedIconPack) and `fluent` (imlui_icons_fluent, imlui.icons.fluent.linked,
#     imlui::fluent_icons::linkedIconPack). A declaration replaces an earlier one of the same name.
#
#   imlui_set_skins(<target> <skin>... [ICONS <pack>...])
#   imlui_set_skins(<target> none)
#
#     The skins and the icon packs executable (or shared library) <target> links. Skins: one or more, each a name
#     declared with imlui_add_skin (imlui's `material` and `fluent`, an app's own), in the order the program registers
#     them; the first is its default design. Naming none is an error. `none` (alone, without ICONS) is the choice of a
#     program that links imlui and draws no UI (a parser's tests, a command-line tool): it links, registers and packs no
#     skin and no icon pack, and a frame or theme it applies is an error at run time ("this program was built with SKINS
#     none"), not a crash; imlui_add_app and imlui_add_ui_tests don't take it (an app and its UI tests draw). Packs:
#     those of the skins listed (`imlui_set_skins(app fluent)`: `fluent` alone), then ICONS, each a name declared with
#     imlui_add_icon_pack or `all` (every pack declared so far). `imlui_set_skins(app fluent ICONS material)` adds
#     Material Icons, for an app's own icons named the Material way. The program lists its packs in the order it names
#     them: its skins' packs in the skins' order, then ICONS (`all`: the other declared packs, in declaration order:
#     imlui's own in folder name order, then an app's in the order it declared them). Skins the chosen ones link without
#     being chosen (a MaterialSkin subclass's target linking imlui::skin_material) are their bases: their files come
#     with the program (linkedBaseSkins()), their designs aren't registered. Generates
#     imlui_app/<target>/imlui_skins.cpp and imlui_icons.cpp in the current binary dir (the definitions of
#     linkedSkins(), linkedBaseSkins() and linkedIconPacks()), adds them to <target>, links the skins', their bases' and
#     the packs' targets, and sets <target>'s properties IMLUI_SKINS_CHOSEN (ON), IMLUI_SKINS (the skin names, or
#     `none`) and IMLUI_ICONS (the pack names, in the program's order). It also writes the program's
#     imlui_features.cpp (linkedFeatures(), cmake/ImluiFeatures.cmake), from the features imlui_set_features chose
#     before or after, none if it is never called. Once per target. imlui_add_app and
#     imlui_add_ui_tests call it (their SKINS and ICONS, else IMLUI_SKINS and IMLUI_ICONS; imlui_add_ui_tests' APP: the
#     app's IMLUI_SKINS and IMLUI_ICONS); a program made with add_executable calls it itself.
#
#   IMLUI_SKINS   cache variable: the skins imlui_add_app and imlui_add_ui_tests link when a call gives no SKINS
#                 (default empty: each call names its own). It doesn't choose for a program made with add_executable.
#   IMLUI_ICONS   cache variable: the packs imlui_add_app links besides its skins' when a call gives no ICONS (default
#                 none: the skins' packs alone; `all`: every pack).
include_guard(GLOBAL)

set(IMLUI_SKINS "" CACHE STRING
    "The skins imlui_add_app and imlui_add_ui_tests link when a call gives no SKINS: names (material fluent); empty: none")
set(IMLUI_ICONS "" CACHE STRING
    "The icon packs imlui_add_app links besides its skins' when a call gives no ICONS: none, all, names (material)")

function(imlui_add_skin name)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "TARGET;MODULE;ENTRY;ICONS;BASE" "")
    set(caller "imlui_add_skin(${name})")
    if(arg_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "${caller}: unknown arguments ${arg_UNPARSED_ARGUMENTS}")
    endif()
    if(NOT name MATCHES "^[a-z][a-z0-9_]*$" OR name STREQUAL "all" OR name STREQUAL "none")
        message(FATAL_ERROR "${caller}: the name must be lowercase letters, digits and _, and not `all` (once the "
                            "keyword for every skin) nor `none` (SKINS none: a program that draws no UI): a skin of "
                            "that name would read as the keyword")
    endif()
    foreach(key TARGET MODULE ENTRY)
        if(NOT arg_${key})
            message(FATAL_ERROR "${caller}: ${key} is required")
        endif()
    endforeach()
    if(NOT TARGET ${arg_TARGET})
        message(FATAL_ERROR "${caller}: ${arg_TARGET} isn't a target")
    endif()
    if(NOT arg_MODULE MATCHES "^[A-Za-z_][A-Za-z0-9_]*(\\.[A-Za-z_][A-Za-z0-9_]*)*$")
        message(FATAL_ERROR "${caller}: MODULE '${arg_MODULE}' isn't a module name")
    endif()
    set_property(GLOBAL APPEND PROPERTY IMLUI_SKINS_DECLARED ${name})
    get_property(declared GLOBAL PROPERTY IMLUI_SKINS_DECLARED)
    list(REMOVE_DUPLICATES declared)
    set_property(GLOBAL PROPERTY IMLUI_SKINS_DECLARED ${declared})
    set_property(GLOBAL PROPERTY _IMLUI_SKIN_TARGET_${name} ${arg_TARGET})
    set_property(GLOBAL PROPERTY _IMLUI_SKIN_MODULE_${name} ${arg_MODULE})
    set_property(GLOBAL PROPERTY _IMLUI_SKIN_ENTRY_${name} "${arg_ENTRY}")
    if(DEFINED arg_ICONS AND NOT arg_ICONS MATCHES "^[a-z][a-z0-9_]*$")
        message(FATAL_ERROR "${caller}: ICONS '${arg_ICONS}' isn't an icon pack name")
    endif()
    set_property(GLOBAL PROPERTY _IMLUI_SKIN_ICONS_${name} "${arg_ICONS}")
    # BASE: the skin it builds on, which a feature's look falls back to (its own look, then its base's, then the
    # feature's neutral one: docs/extending.md, "Feature looks").
    if(arg_BASE)
        get_property(declared GLOBAL PROPERTY IMLUI_SKINS_DECLARED)
        if(NOT arg_BASE IN_LIST declared OR arg_BASE STREQUAL name)
            list(REMOVE_ITEM declared ${name})
            list(JOIN declared ", " known)
            message(FATAL_ERROR "${caller}: BASE ${arg_BASE} isn't a skin declared before it (declared: ${known})")
        endif()
    endif()
    set_property(GLOBAL PROPERTY _IMLUI_SKIN_BASE_${name} "${arg_BASE}")
endfunction()

# The skin <name> and the skins it builds on (BASE, then that one's BASE...), in <out>: [name, base, base's base...].
function(_imlui_skin_chain out name)
    set(chain "")
    set(skin ${name})
    while(skin AND NOT skin IN_LIST chain)
        list(APPEND chain ${skin})
        get_property(skin GLOBAL PROPERTY _IMLUI_SKIN_BASE_${skin})
    endwhile()
    set(${out} ${chain} PARENT_SCOPE)
endfunction()

function(imlui_add_icon_pack name)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "TARGET;MODULE;ENTRY" "")
    set(caller "imlui_add_icon_pack(${name})")
    if(arg_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "${caller}: unknown arguments ${arg_UNPARSED_ARGUMENTS}")
    endif()
    if(NOT name MATCHES "^[a-z][a-z0-9_]*$" OR name STREQUAL "all")
        message(FATAL_ERROR "${caller}: the name must be lowercase letters, digits and _, and not `all`")
    endif()
    foreach(key TARGET MODULE ENTRY)
        if(NOT arg_${key})
            message(FATAL_ERROR "${caller}: ${key} is required")
        endif()
    endforeach()
    if(NOT TARGET ${arg_TARGET})
        message(FATAL_ERROR "${caller}: ${arg_TARGET} isn't a target")
    endif()
    if(NOT arg_MODULE MATCHES "^[A-Za-z_][A-Za-z0-9_]*(\\.[A-Za-z_][A-Za-z0-9_]*)*$")
        message(FATAL_ERROR "${caller}: MODULE '${arg_MODULE}' isn't a module name")
    endif()
    set_property(GLOBAL APPEND PROPERTY IMLUI_ICONS_DECLARED ${name})
    get_property(declared GLOBAL PROPERTY IMLUI_ICONS_DECLARED)
    list(REMOVE_DUPLICATES declared)
    set_property(GLOBAL PROPERTY IMLUI_ICONS_DECLARED ${declared})
    set_property(GLOBAL PROPERTY _IMLUI_ICONS_TARGET_${name} ${arg_TARGET})
    set_property(GLOBAL PROPERTY _IMLUI_ICONS_MODULE_${name} ${arg_MODULE})
    set_property(GLOBAL PROPERTY _IMLUI_ICONS_ENTRY_${name} "${arg_ENTRY}")
endfunction()

# ------------------------------------------------------------------ imlui_skin, imlui_icon_pack: an add-on by folder
# Whether this call builds one of imlui's own add-ons: src/CMakeLists.txt sets _IMLUI_LIBRARY_SOURCE_DIR (its folder)
# for itself and the folders below it, so the add-ons under src/imlui/ get imlui's aliases, its install rules and its
# file set base (src/, as the library's modules).
function(_imlui_addon_is_own out)
    if(DEFINED _IMLUI_LIBRARY_SOURCE_DIR)
        set(${out} ON PARENT_SCOPE)
    else()
        set(${out} OFF PARENT_SCOPE)
    endif()
endfunction()

# The targets of add-on <name> of <kind> (skin, icons, feature: cmake/ImluiFeatures.cmake) from folder <dir>:
# <target>_core (the modules) and <target> (the *.cpp and the files), or <target> alone, holding the modules, when it
# has neither. A program links <target>.
function(_imlui_add_addon_targets kind name dir target base_dir resources links)
    _imlui_addon_is_own(own)
    file(GLOB modules CONFIGURE_DEPENDS ${dir}/*.cppm)
    file(GLOB units CONFIGURE_DEPENDS ${dir}/*.cpp)
    if(NOT modules)
        if(kind STREQUAL "skin")
            set(caller "imlui_skin(${name})")
        elseif(kind STREQUAL "feature")
            set(caller "imlui_feature(${name})")
        else()
            set(caller "imlui_icon_pack(${name})")
        endif()
        message(FATAL_ERROR "${caller}: no modules (*.cppm) in ${dir}")
    endif()
    if(own)
        set(imlui_modules imlui_core)
    else()
        set(imlui_modules imlui::imlui)
    endif()
    if(units OR resources)
        set(core ${target}_core)
    else()
        set(core ${target})
    endif()
    add_library(${core} STATIC)
    target_sources(${core} PUBLIC FILE_SET CXX_MODULES BASE_DIRS ${base_dir} FILES ${modules})
    target_link_libraries(${core} PUBLIC ${imlui_modules} ${links})
    # The modules import the imgui wrapper, whose headers imlui_core links privately (as imlui_testing does).
    if(TARGET ext::imgui)
        target_link_libraries(${core} PRIVATE ext::imgui)
    endif()
    target_compile_features(${core} PUBLIC cxx_std_23)
    imlui_set_warnings(${core})
    imlui_set_hardening(${core})

    # Its files: as the library's own (src/CMakeLists.txt), the build tree's variant follows IMLUI_EMBED_RESOURCES and
    # IMLUI_DEV_PATHS (a packed build writes <target>.pak next to the executables, which an Android app's APK carries
    # when it chooses the add-on), an install's is always embedded, without source folders. imlui's own archives go
    # where imlui.pak goes: the runtime output folder, else src/'s binary folder (a parent project that sets no
    # CMAKE_RUNTIME_OUTPUT_DIRECTORY).
    if(own AND NOT CMAKE_RUNTIME_OUTPUT_DIRECTORY)
        set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/src)
    endif()
    if(NOT core STREQUAL target)
        _imlui_add_addon_files(${target} ${target} "${units}" "${resources}" ${IMLUI_EMBED_RESOURCES} ${IMLUI_DEV_PATHS})
        target_link_libraries(${target} PUBLIC ${core})
    endif()
    # Built only for a program that links it: a build whose programs all leave it out neither compiles it nor writes
    # its archive. An install of imlui builds the modules (it installs them).
    set_target_properties(${target} PROPERTIES EXCLUDE_FROM_ALL ON)
    if(TARGET imlui_resources_pak_${target}) # a packed build's archive (ImluiResources.cmake)
        set_target_properties(imlui_resources_pak_${target} PROPERTIES EXCLUDE_FROM_ALL ON)
    endif()
    if(NOT (own AND IMLUI_INSTALL))
        set_target_properties(${core} PROPERTIES EXCLUDE_FROM_ALL ON)
    endif()
    if(NOT own)
        return()
    endif()
    if(kind STREQUAL "skin")
        set(export skin_${name})
    elseif(kind STREQUAL "feature")
        set(export feature_${name})
    else()
        set(export icons_${name})
    endif()
    add_library(imlui::${export} ALIAS ${target})
    set_property(GLOBAL PROPERTY _IMLUI_ADDON_EXPORT_${kind}_${name} imlui::${export})
    if(NOT IMLUI_INSTALL)
        return()
    endif()
    # An installed package exports <target>_core as imlui::<export> (an imported target must hold the modules itself,
    # for CMake to build their BMIs), which links imlui::<export>_files, as imlui::imlui links imlui::imlui_files.
    set(installed ${core})
    if(NOT core STREQUAL target)
        set(files ${target}_files_install)
        _imlui_add_addon_files(${files} ${target} "${units}" "${resources}" ON OFF)
        # PRIVATE, as imlui_files_install's link to imlui_core: the imported targets link each other.
        target_link_libraries(${files} PRIVATE ${core})
        set_target_properties(${files} PROPERTIES EXPORT_NAME ${export}_files OUTPUT_NAME ${target}_files)
        target_link_libraries(${core} INTERFACE $<INSTALL_INTERFACE:imlui::${export}_files>)
        list(APPEND installed ${files})
    endif()
    set_target_properties(${core} PROPERTIES EXPORT_NAME ${export})
    # Here, in the add-on's folder: CMake records where a module file set is installed only from install rules in the
    # target's own directory.
    install(TARGETS ${installed} EXPORT imluiTargets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        FILE_SET CXX_MODULES DESTINATION ${IMLUI_INSTALL_MODULEDIR}
    )
endfunction()

# The files target <target> of the add-on <name> (its files target in the build tree): its implementation units <units>
# and its manifest <resources> (embedded into the module imlui.embedded.<name>, or packed into <name>.pak).
function(_imlui_add_addon_files target name units resources embed dev_paths)
    add_library(${target} STATIC)
    if(units)
        target_sources(${target} PRIVATE ${units})
    endif()
    imlui_set_warnings(${target})
    imlui_set_hardening(${target})
    if(resources)
        imlui_add_resources(${target} ${resources} NAME ${name} EMBED ${embed} DEV_PATHS ${dev_paths} PRIVATE)
    endif()
endfunction()

# The options imlui_skin and imlui_icon_pack share (the caller's arguments after <name>, passed after <extra_one>),
# parsed into arg_* in the caller with the defaults filled in: DIR (absolute), TARGET, MODULE, ENTRY, RESOURCES
# (absolute, or empty), BASE_DIR, LINKS, and <extra_one> (a one-value option of the caller's own, or empty).
macro(_imlui_parse_addon kind name default_target default_module default_entry extra_one)
    cmake_parse_arguments(arg "" "DIR;TARGET;MODULE;ENTRY;RESOURCES;BASE_DIR;${extra_one}" "LINKS" ${ARGN})
    if(arg_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "imlui_${kind}(${name}): unknown arguments ${arg_UNPARSED_ARGUMENTS}")
    endif()
    if(NOT arg_DIR)
        set(arg_DIR ${CMAKE_CURRENT_SOURCE_DIR})
    endif()
    cmake_path(ABSOLUTE_PATH arg_DIR BASE_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} NORMALIZE)
    string(REGEX REPLACE "/$" "" arg_DIR "${arg_DIR}")
    if(NOT IS_DIRECTORY ${arg_DIR})
        message(FATAL_ERROR "imlui_${kind}(${name}): DIR ${arg_DIR} isn't a folder")
    endif()
    if(NOT arg_TARGET)
        set(arg_TARGET ${default_target})
    endif()
    if(NOT arg_MODULE)
        set(arg_MODULE ${default_module})
    endif()
    if(NOT arg_ENTRY)
        set(arg_ENTRY ${default_entry})
    endif()
    if(arg_RESOURCES)
        cmake_path(ABSOLUTE_PATH arg_RESOURCES BASE_DIRECTORY ${arg_DIR} NORMALIZE)
    elseif(EXISTS ${arg_DIR}/resources.lua)
        set(arg_RESOURCES ${arg_DIR}/resources.lua)
    endif()
    if(NOT arg_BASE_DIR)
        _imlui_addon_is_own(_imlui_own)
        if(_imlui_own)
            set(arg_BASE_DIR ${_IMLUI_LIBRARY_SOURCE_DIR})
        else()
            set(arg_BASE_DIR ${arg_DIR})
        endif()
        unset(_imlui_own)
    endif()
    cmake_path(ABSOLUTE_PATH arg_BASE_DIR BASE_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} NORMALIZE)
endmacro()

function(imlui_skin name)
    # imlui's own skins: imlui.skin.<name>.linked, imlui::<name>::linkedSkin; an app's: <name>.skin,
    # ::<name>::linkedSkin.
    _imlui_addon_is_own(own)
    if(own)
        set(module imlui.skin.${name}.linked)
        set(entry imlui::${name}::linkedSkin)
    else()
        set(module ${name}.skin)
        # Qualified from the global namespace: the generated list is in namespace imlui, where a skin named like one of
        # imlui's namespaces (text, layout) would find that one first.
        set(entry ::${name}::linkedSkin)
    endif()
    _imlui_parse_addon(skin ${name} imlui_skin_${name} ${module} ${entry} "ICONS;BASE" ${ARGN})
    # BASE: the skin it builds on, whose modules (and files) its own link, and whose feature looks it inherits.
    set(links ${arg_LINKS})
    set(base "")
    if(arg_BASE)
        get_property(base_target GLOBAL PROPERTY _IMLUI_SKIN_TARGET_${arg_BASE})
        if(NOT base_target)
            get_property(declared GLOBAL PROPERTY IMLUI_SKINS_DECLARED)
            list(JOIN declared ", " known)
            message(FATAL_ERROR "imlui_skin(${name}): BASE ${arg_BASE} isn't a skin declared before it "
                                "(declared: ${known})")
        endif()
        list(APPEND links ${base_target})
        set(base BASE ${arg_BASE})
    endif()
    _imlui_add_addon_targets(skin ${name} ${arg_DIR} ${arg_TARGET} ${arg_BASE_DIR} "${arg_RESOURCES}" "${links}")
    set(icons "")
    if(DEFINED arg_ICONS)
        set(icons ICONS ${arg_ICONS})
    endif()
    imlui_add_skin(${name} TARGET ${arg_TARGET} MODULE ${arg_MODULE} ENTRY ${arg_ENTRY} ${icons} ${base})
endfunction()

function(imlui_icon_pack name)
    # imlui's own packs: imlui.icons.<name>.linked, imlui::<name>_icons::linkedIconPack; an app's: <name>.icons,
    # ::<name>::linkedIconPack.
    _imlui_addon_is_own(own)
    if(own)
        set(module imlui.icons.${name}.linked)
        set(entry imlui::${name}_icons::linkedIconPack)
    else()
        set(module ${name}.icons)
        set(entry ::${name}::linkedIconPack) # from the global namespace, as imlui_skin's
    endif()
    _imlui_parse_addon(icon_pack ${name} imlui_icons_${name} ${module} ${entry} "" ${ARGN})
    _imlui_add_addon_targets(icons ${name} ${arg_DIR} ${arg_TARGET} ${arg_BASE_DIR} "${arg_RESOURCES}" "${arg_LINKS}")
    imlui_add_icon_pack(${name} TARGET ${arg_TARGET} MODULE ${arg_MODULE} ENTRY ${arg_ENTRY})
endfunction()

# Adds every add-on folder under <dir> (src/imlui/skin/, src/imlui/icons/): each folder there that has a CMakeLists.txt,
# in name order. Sets <out> to those folders, which the library's own module glob leaves out (src/CMakeLists.txt).
function(_imlui_addon_folders out dir)
    # CONFIGURE_DEPENDS: a build re-runs the glob, so a folder that gains (or loses) its CMakeLists.txt re-configures.
    file(GLOB lists CONFIGURE_DEPENDS ${dir}/*/CMakeLists.txt)
    list(SORT lists)
    set(folders "")
    foreach(list_file IN LISTS lists)
        cmake_path(GET list_file PARENT_PATH folder)
        list(APPEND folders ${folder})
    endforeach()
    set(${out} ${folders} PARENT_SCOPE)
endfunction()

# Writes <file>: imlui's own skins, icon packs and features (the ones imlui_skin, imlui_icon_pack and imlui_feature
# declared with an installed copy), declared as the installed package names them, for imluiConfig.cmake to include.
# Packs first, in the order they were declared, then the skins, then the features.
function(_imlui_write_addons_declarations file)
    set(text "# Generated by imlui's build (cmake/ImluiSkins.cmake): imlui's skins, icon packs and features, as installed. Do not edit.\n")
    get_property(packs GLOBAL PROPERTY IMLUI_ICONS_DECLARED)
    foreach(name IN LISTS packs)
        get_property(target GLOBAL PROPERTY _IMLUI_ADDON_EXPORT_icons_${name})
        if(NOT target)
            continue()
        endif()
        get_property(module GLOBAL PROPERTY _IMLUI_ICONS_MODULE_${name})
        get_property(entry GLOBAL PROPERTY _IMLUI_ICONS_ENTRY_${name})
        string(APPEND text "imlui_add_icon_pack(${name} TARGET ${target} MODULE ${module} ENTRY ${entry})\n")
    endforeach()
    get_property(skins GLOBAL PROPERTY IMLUI_SKINS_DECLARED)
    foreach(name IN LISTS skins)
        get_property(target GLOBAL PROPERTY _IMLUI_ADDON_EXPORT_skin_${name})
        if(NOT target)
            continue()
        endif()
        get_property(module GLOBAL PROPERTY _IMLUI_SKIN_MODULE_${name})
        get_property(entry GLOBAL PROPERTY _IMLUI_SKIN_ENTRY_${name})
        get_property(icons GLOBAL PROPERTY _IMLUI_SKIN_ICONS_${name})
        get_property(base GLOBAL PROPERTY _IMLUI_SKIN_BASE_${name})
        set(pack "")
        if(icons)
            set(pack " ICONS ${icons}")
        endif()
        if(base)
            string(APPEND pack " BASE ${base}")
        endif()
        string(APPEND text "imlui_add_skin(${name} TARGET ${target} MODULE ${module} ENTRY ${entry}${pack})\n")
    endforeach()
    _imlui_append_feature_declarations(text) # then the features (cmake/ImluiFeatures.cmake)
    file(CONFIGURE OUTPUT ${file} CONTENT "${text}" @ONLY)
endfunction()

# The fix every "no skin chosen" error shows, for <target>.
function(_imlui_skins_hint out target)
    get_property(declared GLOBAL PROPERTY IMLUI_SKINS_DECLARED)
    list(JOIN declared ", " known)
    string(CONCAT hint "Every program that links imlui names the skins it draws with, the first being its default "
                       "design: imlui_add_app(${target} <sources> ... SKINS material), or after add_executable "
                       "imlui_set_skins(${target} material) (skins declared: ${known}; docs/getting-started.md); "
                       "an app's UI tests take the app's with imlui_add_ui_tests(${target} APP <app>), and a program "
                       "that draws no UI chooses imlui_set_skins(${target} none)")
    set(${out} "${hint}" PARENT_SCOPE)
endfunction()

# The declared skin names <skins> (each once, in order), in <out>. None is an error, and so is `none` (SKINS none, a
# program that draws no UI: only imlui_set_skins takes it, _imlui_set_skins).
function(_imlui_resolve_skins out caller target skins)
    get_property(declared GLOBAL PROPERTY IMLUI_SKINS_DECLARED)
    set(names "")
    foreach(skin IN LISTS skins)
        if(skin STREQUAL "")
            continue()
        elseif(skin STREQUAL "none")
            message(FATAL_ERROR "${caller}: SKINS none is only for a program that draws no UI, made with "
                                "add_executable (or add_library SHARED) and imlui_set_skins(<target> none); an app "
                                "and its UI tests draw, so they name their skins (e.g. SKINS material)")
        elseif(skin IN_LIST declared)
            list(APPEND names ${skin})
        else()
            list(JOIN declared ", " known)
            set(gone "")
            if(skin STREQUAL "all")
                set(gone ": `all` is no longer a choice, name the skins, e.g. `material fluent` (an IMLUI_SKINS cached "
                         "as `all` by an older imlui: set it to the names, or empty)")
            endif()
            message(FATAL_ERROR "${caller}: no skin '${skin}' (declared with imlui_add_skin: ${known})${gone}")
        endif()
    endforeach()
    list(REMOVE_DUPLICATES names)
    if(NOT names)
        _imlui_skins_hint(hint ${target})
        message(FATAL_ERROR "${caller}: no skin chosen. ${hint}.")
    endif()
    set(${out} ${names} PARENT_SCOPE)
endfunction()

# The declared skins that the skins <names> link (their targets, through the targets those link) without being among
# them, in <out>, in declaration order: a skin that derives from another (imlui_skin(... LINKS imlui::skin_material))
# needs that skin's files (its fonts), not its design. Links added to a skin's target after the program chose it aren't
# seen.
function(_imlui_skin_bases out names)
    get_property(declared GLOBAL PROPERTY IMLUI_SKINS_DECLARED)
    set(candidates "")
    foreach(skin IN LISTS declared)
        if(skin IN_LIST names)
            continue()
        endif()
        get_property(target GLOBAL PROPERTY _IMLUI_SKIN_TARGET_${skin})
        if(TARGET "${target}")
            get_target_property(aliased ${target} ALIASED_TARGET)
            if(aliased)
                set(target ${aliased})
            endif()
            list(APPEND candidates ${skin})
            set(resolved_${skin} ${target})
        endif()
    endforeach()
    set(queue "")
    foreach(skin IN LISTS names)
        get_property(target GLOBAL PROPERTY _IMLUI_SKIN_TARGET_${skin})
        list(APPEND queue ${target})
    endforeach()
    set(seen "")
    set(reached "")
    while(queue)
        list(POP_FRONT queue item)
        if(item MATCHES "^\\$<LINK_ONLY:([^$<>]+)>$")
            set(item ${CMAKE_MATCH_1})
        endif()
        if(item MATCHES "^::@" OR item MATCHES "\\$<" OR NOT TARGET "${item}")
            continue()
        endif()
        get_target_property(aliased ${item} ALIASED_TARGET)
        if(aliased)
            set(item ${aliased})
        endif()
        if(item IN_LIST seen)
            continue()
        endif()
        list(APPEND seen ${item})
        foreach(skin IN LISTS candidates)
            if(resolved_${skin} STREQUAL item)
                list(APPEND reached ${skin})
            endif()
        endforeach()
        foreach(property IN ITEMS LINK_LIBRARIES INTERFACE_LINK_LIBRARIES)
            get_target_property(type ${item} TYPE)
            if(property STREQUAL "LINK_LIBRARIES" AND type STREQUAL "INTERFACE_LIBRARY")
                continue()
            endif()
            get_target_property(imported ${item} IMPORTED)
            if(property STREQUAL "LINK_LIBRARIES" AND imported)
                continue()
            endif()
            get_target_property(links ${item} ${property})
            if(links)
                list(APPEND queue ${links})
            endif()
        endforeach()
    endwhile()
    set(bases "")
    foreach(skin IN LISTS candidates)
        if(skin IN_LIST reached)
            list(APPEND bases ${skin})
        endif()
    endforeach()
    set(${out} ${bases} PARENT_SCOPE)
endfunction()

# Writes <file>, the definitions of linkedSkins() for the declared skins <names> and linkedBaseSkins() for <bases>
# (_imlui_skin_bases), and sets <out> to their targets.
# file(CONFIGURE) writes only when the text changed, so a re-configure doesn't rebuild the program.
function(_imlui_write_skins_source out file label names bases)
    set(imports "")
    set(targets "")
    foreach(kind IN ITEMS names bases)
        set(${kind}_entries "")
        foreach(name IN LISTS ${kind})
            get_property(target GLOBAL PROPERTY _IMLUI_SKIN_TARGET_${name})
            get_property(module GLOBAL PROPERTY _IMLUI_SKIN_MODULE_${name})
            get_property(entry GLOBAL PROPERTY _IMLUI_SKIN_ENTRY_${name})
            string(APPEND imports "import ${module};\n")
            list(APPEND ${kind}_entries "${entry}")
            list(APPEND targets ${target})
        endforeach()
    endforeach()
    list(LENGTH names count)
    list(LENGTH bases base_count)
    list(JOIN names_entries ", " entries)
    list(JOIN bases_entries ", " base_entries)
    list(JOIN names ", " listed)
    if(names)
        set(listed "${listed} (the first: its default design)")
    else()
        set(listed "none (SKINS none: it draws no UI)")
    endif()
    set(based "")
    if(bases)
        list(JOIN bases ", " based)
        set(based " Their files also come from ${based}, which they derive from.")
    endif()
    # `static const`, not constexpr: an entry may be a call. An implementation unit of imlui.skin.linked, compiled
    # into the program, as default_config.cpp is an implementation unit compiled outside imlui_core.
    file(CONFIGURE OUTPUT ${file} CONTENT [=[
// Generated by cmake/ImluiSkins.cmake for @label@: the skins it links, @listed@.@based@
// Do not edit.
module imlui.skin.linked;

import std;

@imports@
namespace imlui {

std::span<const LinkedSkin> linkedSkins() {
    static const std::array<LinkedSkin, @count@> skins{@entries@};
    return skins;
}

std::span<const LinkedSkin> linkedBaseSkins() {
    static const std::array<LinkedSkin, @base_count@> skins{@base_entries@};
    return skins;
}

} // namespace imlui
]=] @ONLY)
    set(${out} ${targets} PARENT_SCOPE)
endfunction()

# The icon packs a program links (each once), in <out>: those of the declared skins <skins>, in their order, then the
# packs <icons> (`all`: every declared one, in declaration order; names). A skin's pack that isn't declared is an
# error, as an unknown name is, and so is no pack at all: every icon the controls draw would be a placeholder.
function(_imlui_resolve_icons out caller skins icons)
    get_property(declared GLOBAL PROPERTY IMLUI_ICONS_DECLARED)
    list(JOIN declared ", " known)
    set(wanted "")
    foreach(skin IN LISTS skins)
        get_property(pack GLOBAL PROPERTY _IMLUI_SKIN_ICONS_${skin})
        if(pack AND NOT pack IN_LIST declared)
            message(FATAL_ERROR "${caller}: skin '${skin}' draws with the icon pack '${pack}', which isn't declared "
                                "(imlui_add_icon_pack: ${known})")
        endif()
        list(APPEND wanted ${pack})
    endforeach()
    foreach(pack IN LISTS icons)
        if(pack STREQUAL "all")
            list(APPEND wanted ${declared})
        elseif(pack STREQUAL "")
            continue()
        elseif(pack IN_LIST declared)
            list(APPEND wanted ${pack})
        else()
            message(FATAL_ERROR "${caller}: no icon pack '${pack}' (declared with imlui_add_icon_pack: ${known}; also "
                                "`all`)")
        endif()
    endforeach()
    if(NOT wanted)
        list(JOIN skins ", " chosen)
        message(FATAL_ERROR "${caller}: the skins chosen (${chosen}) name no icon pack and ICONS adds none, so every "
                            "icon would draw as a placeholder: give the skin its pack (imlui_add_skin's ICONS) or the "
                            "program one (ICONS <pack>; declared: ${known})")
    endif()
    # The order the program names them in, which is the order a plain icon name tries the packs that aren't its
    # design's (not the declaration order: imlui's own add-ons are declared in folder order).
    list(REMOVE_DUPLICATES wanted)
    set(${out} ${wanted} PARENT_SCOPE)
endfunction()

# Writes <file>, the definition of linkedIconPacks() for the declared packs <names>, and sets <out> to their targets.
function(_imlui_write_icons_source out file label names)
    set(imports "")
    set(entries "")
    set(targets "")
    foreach(name IN LISTS names)
        get_property(target GLOBAL PROPERTY _IMLUI_ICONS_TARGET_${name})
        get_property(module GLOBAL PROPERTY _IMLUI_ICONS_MODULE_${name})
        get_property(entry GLOBAL PROPERTY _IMLUI_ICONS_ENTRY_${name})
        string(APPEND imports "import ${module};\n")
        list(APPEND entries "${entry}")
        list(APPEND targets ${target})
    endforeach()
    list(LENGTH names count)
    list(JOIN entries ", " entries)
    list(JOIN names ", " listed)
    if(NOT names)
        set(listed "none")
    endif()
    # As _imlui_write_skins_source: an implementation unit of imlui.theme.linked_icons.
    file(CONFIGURE OUTPUT ${file} CONTENT [=[
// Generated by cmake/ImluiSkins.cmake for @label@: the icon packs it links, @listed@. Do not edit.
module imlui.theme.linked_icons;

import std;

@imports@
namespace imlui {

std::span<const LinkedIconPack> linkedIconPacks() {
    static const std::array<LinkedIconPack, @count@> packs{@entries@};
    return packs;
}

} // namespace imlui
]=] @ONLY)
    set(${out} ${targets} PARENT_SCOPE)
endfunction()

function(imlui_set_skins target)
    set(caller "imlui_set_skins(${target})")
    if(NOT TARGET ${target})
        message(FATAL_ERROR "${caller}: no such target")
    endif()
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "" "ICONS")
    _imlui_set_skins(${target} "${caller}" ${CMAKE_CURRENT_BINARY_DIR} "${arg_UNPARSED_ARGUMENTS}" "${arg_ICONS}")
endfunction()

# imlui_set_skins' work for <target>, with its skins <skins> (`none`, or names) and packs <icons>, writing the generated
# sources into <binary_dir>/imlui_app/<target>/ (imlui_add_ui_tests' APP chooses at the end of the configure, in the
# top-level directory's scope: the test program's own binary dir).
function(_imlui_set_skins target caller binary_dir skins icons)
    get_target_property(type ${target} TYPE)
    if(NOT type MATCHES "^(EXECUTABLE|SHARED_LIBRARY|MODULE_LIBRARY)$")
        message(FATAL_ERROR "${caller}: only a program (an executable, a shared library) chooses skins, not a "
                            "${type}: the choice is made where the program is linked")
    endif()
    get_target_property(chosen ${target} IMLUI_SKINS_CHOSEN)
    if(chosen)
        message(FATAL_ERROR "${caller}: its skins are already chosen (imlui_add_app's SKINS, imlui_add_ui_tests, or an "
                            "earlier imlui_set_skins)")
    endif()
    set(folder ${binary_dir}/imlui_app/${target})
    if("none" IN_LIST skins)
        # SKINS none: a program that links imlui and draws no UI (a parser's tests, a command-line tool). It links no
        # skin and no icon pack, so no skin's or pack's code or files, registers none, and its lists are empty: a frame
        # or a theme it applies is an error at run time (imlui.skin.registry), not a crash.
        set(others ${skins})
        list(REMOVE_ITEM others none "")
        if(others)
            list(JOIN others ", " others)
            message(FATAL_ERROR "${caller}: `none` (a program that draws no UI) with skins (${others}): name the skins "
                                "the program draws with, or `none` alone")
        endif()
        if(NOT icons STREQUAL "")
            message(FATAL_ERROR "${caller}: `none` (a program that draws no UI) with ICONS ${icons}: a program with no "
                                "skin draws no icons")
        endif()
        _imlui_write_skins_source(targets ${folder}/imlui_skins.cpp ${target} "" "")
        _imlui_write_icons_source(icon_targets ${folder}/imlui_icons.cpp ${target} "")
        target_sources(${target} PRIVATE ${folder}/imlui_skins.cpp ${folder}/imlui_icons.cpp)
        set_target_properties(${target} PROPERTIES IMLUI_SKINS_CHOSEN ON IMLUI_SKINS none IMLUI_ICONS ""
                                                   _IMLUI_SKIN_TARGETS "" _IMLUI_ICON_TARGETS ""
                                                   _IMLUI_APP_FOLDER ${folder})
        _imlui_link_program_addons(${target}) # its features (cmake/ImluiFeatures.cmake)
        _imlui_skins_chosen_for_waiting(${target}) # an error for UI tests waiting on it
        return()
    endif()
    _imlui_resolve_skins(names "${caller}" ${target} "${skins}")
    _imlui_resolve_icons(packs "${caller}" "${names}" "${icons}")
    _imlui_skin_bases(bases "${names}")
    _imlui_write_skins_source(targets ${folder}/imlui_skins.cpp ${target} "${names}" "${bases}")
    _imlui_write_icons_source(icon_targets ${folder}/imlui_icons.cpp ${target} "${packs}")
    target_sources(${target} PRIVATE ${folder}/imlui_skins.cpp ${folder}/imlui_icons.cpp)
    target_link_libraries(${target} PRIVATE ${targets} ${icon_targets})
    set_target_properties(${target} PROPERTIES IMLUI_SKINS_CHOSEN ON IMLUI_SKINS "${names}" IMLUI_ICONS "${packs}"
                                               _IMLUI_SKIN_TARGETS "${targets}" _IMLUI_ICON_TARGETS "${icon_targets}"
                                               _IMLUI_APP_FOLDER ${folder})
    # Its features, and what a feature has for one of its skins (cmake/ImluiFeatures.cmake): where the two choices meet.
    _imlui_link_program_addons(${target})
    _imlui_skins_chosen_for_waiting(${target})
endfunction()

# imlui_add_ui_tests(<target> APP <app>): <target> takes <app>'s skins and packs (IMLUI_SKINS, IMLUI_ICONS): now when
# <app> has chosen them, else the moment it chooses (_imlui_skins_chosen_for_waiting, from _imlui_set_skins), so <app>
# may be made later, in another directory, and choose with imlui_add_app or imlui_set_skins. Either way <target> chooses
# in a scope that sees the skins' and packs' targets: the call's (which sees imlui::testing) or the app's (which chose
# them), never the top-level directory's, which doesn't see imported targets of an imlui found in a subdirectory. A UI
# test program can be another's app: it takes its own app's choice first, then passes it on.
function(_imlui_skins_from_app target app)
    set_target_properties(${target} PROPERTIES _IMLUI_SKINS_APP ${app} _IMLUI_SKINS_APP_DIR ${CMAKE_CURRENT_BINARY_DIR})
    if(TARGET ${app})
        get_target_property(chosen ${app} IMLUI_SKINS_CHOSEN)
        if(chosen)
            _imlui_take_app_skins(${target})
            return()
        endif()
    endif()
    set_property(GLOBAL APPEND PROPERTY _IMLUI_SKINS_FROM_APP ${target})
endfunction()

# <target> (with _IMLUI_SKINS_APP set, its app having chosen) chooses its app's skins and packs; an app that chose
# `none` is an error.
function(_imlui_take_app_skins target)
    get_target_property(app ${target} _IMLUI_SKINS_APP)
    get_target_property(binary_dir ${target} _IMLUI_SKINS_APP_DIR)
    get_target_property(skins ${app} IMLUI_SKINS)
    get_target_property(icons ${app} IMLUI_ICONS)
    if(skins STREQUAL "none")
        message(FATAL_ERROR "imlui_add_ui_tests(${target} APP ${app}): ${app} chose SKINS none, a program that draws no "
                            "UI: its UI tests would have no skin to draw with")
    endif()
    if(NOT icons)
        set(icons "")
    endif()
    # The app's features too (imlui_add_ui_tests doesn't take FEATURES with APP): now, or when the app names them.
    _imlui_features_from_app(${target} ${app})
    # The app's packs, in its order: its skins' packs come first in both, so the order and the list are the same.
    _imlui_set_skins(${target} "imlui_add_ui_tests(${target} APP ${app})" ${binary_dir} "${skins}" "${icons}")
endfunction()

# <chosen> just chose its skins: the UI tests waiting for them (APP <chosen>, or an alias of it) take them, in this
# scope; those waiting for one of them follow (_imlui_set_skins calls this again).
function(_imlui_skins_chosen_for_waiting chosen)
    get_property(waiting GLOBAL PROPERTY _IMLUI_SKINS_FROM_APP)
    if(NOT waiting)
        return()
    endif()
    set(ready "")
    foreach(target IN LISTS waiting)
        get_target_property(app ${target} _IMLUI_SKINS_APP)
        if(NOT TARGET ${app})
            continue()
        endif()
        get_target_property(aliased ${app} ALIASED_TARGET)
        if(aliased)
            set(app ${aliased})
        endif()
        if(app STREQUAL chosen)
            list(APPEND ready ${target})
        endif()
    endforeach()
    if(NOT ready)
        return()
    endif()
    list(REMOVE_ITEM waiting ${ready})
    set_property(GLOBAL PROPERTY _IMLUI_SKINS_FROM_APP "${waiting}")
    foreach(target IN LISTS ready)
        _imlui_take_app_skins(${target})
    endforeach()
endfunction()

# At the end of the configure: a UI test program still waiting for its app's skins is an error, which names the cause at
# the end of its chain of APPs: no such target, an app that chose no skins, or APPs that wait for each other.
function(_imlui_report_waiting_for_app)
    get_property(waiting GLOBAL PROPERTY _IMLUI_SKINS_FROM_APP)
    if(NOT waiting)
        return()
    endif()
    list(GET waiting 0 target)
    get_target_property(app ${target} _IMLUI_SKINS_APP)
    set(caller "imlui_add_ui_tests(${target} APP ${app})")
    set(chain ${target})
    set(via "")
    while(TRUE)
        if(app IN_LIST chain)
            list(APPEND chain ${app})
            list(JOIN chain " -> " cycle)
            message(FATAL_ERROR "${caller}: the UI test programs take their skins from each other in a cycle (APP): "
                                "${cycle}; one of them names its own (SKINS)")
        endif()
        list(APPEND chain ${app})
        if(NOT TARGET ${app})
            message(FATAL_ERROR "${caller}: ${via}no target ${app} (by the end of the configure): APP names the app's "
                                "target, made with imlui_add_app, or add_executable and imlui_set_skins")
        endif()
        get_target_property(next ${app} _IMLUI_SKINS_APP)
        if(NOT next)
            break()
        endif()
        string(APPEND via "${app} takes its skins from ${next} (APP), and ")
        set(app ${next})
    endwhile()
    message(FATAL_ERROR "${caller}: ${via}${app} chose no skins (by the end of the configure), so there are none to "
                        "take: give it SKINS (imlui_add_app) or call imlui_set_skins(${app} <skin>...), or give the UI "
                        "tests their own SKINS instead of APP")
endfunction()

# The targets that are imlui's library (src/CMakeLists.txt: imlui; an install's imluiConfig.cmake: imlui::imlui), what
# the deferred check below looks for in a program's links.
function(_imlui_set_core_target target)
    set_property(GLOBAL APPEND PROPERTY _IMLUI_CORE_TARGETS ${target})
endfunction()

# Whether <target> links one of the _IMLUI_CORE_TARGETS, directly or through the targets it links (their
# INTERFACE_LINK_LIBRARIES, PRIVATE ones of a static library included), in <out>. A generator expression other than
# $<LINK_ONLY:...> is skipped: imlui::imlui's own check (the link interface, src/CMakeLists.txt) covers what it hides.
function(_imlui_links_core out target)
    get_property(cores GLOBAL PROPERTY _IMLUI_CORE_TARGETS)
    get_target_property(queue ${target} LINK_LIBRARIES)
    set(seen "")
    set(found OFF)
    while(queue)
        list(POP_FRONT queue item)
        if(item MATCHES "^\\$<LINK_ONLY:([^$<>]+)>$")
            set(item ${CMAKE_MATCH_1})
        endif()
        if(item MATCHES "^::@" OR item MATCHES "\\$<" OR NOT TARGET "${item}")
            continue()
        endif()
        get_target_property(aliased ${item} ALIASED_TARGET)
        if(aliased)
            set(item ${aliased})
        endif()
        if(item IN_LIST seen)
            continue()
        endif()
        list(APPEND seen ${item})
        if(item IN_LIST cores)
            set(found ON)
            break()
        endif()
        get_target_property(links ${item} INTERFACE_LINK_LIBRARIES)
        if(links)
            list(APPEND queue ${links})
        endif()
    endwhile()
    set(${out} ${found} PARENT_SCOPE)
endfunction()

# Run at the end of directory <root>'s configure (cmake_language(DEFER)): every executable and shared library of <root>
# and the directories below it that links imlui must have chosen its skins (imlui_set_skins, IMLUI_SKINS_CHOSEN). One
# error names them all, each with its directory, and shows how to choose. The top-level directory's check (below)
# covers the whole build, except the targets that link an installed imlui found by a find_package() in a subdirectory:
# its imported targets are visible only there and below, so imluiConfig.cmake defers a check of that directory too
# (_imlui_defer_skins_check), which runs in its scope.
function(_imlui_check_skins_chosen root)
    # The top-level directory's check, the last: a UI test program still waiting for its app's skins (APP) is an
    # error. A subdirectory's check (an installed imlui found there) leaves the waiting ones out: their app may come
    # later.
    if(root STREQUAL CMAKE_SOURCE_DIR)
        _imlui_report_waiting_for_app()
    endif()
    get_property(waiting GLOBAL PROPERTY _IMLUI_SKINS_FROM_APP)
    set(dirs ${root})
    set(missing "")
    set(first "")
    while(dirs)
        list(POP_FRONT dirs dir)
        get_property(subdirs DIRECTORY ${dir} PROPERTY SUBDIRECTORIES)
        list(APPEND dirs ${subdirs})
        get_property(targets DIRECTORY ${dir} PROPERTY BUILDSYSTEM_TARGETS)
        foreach(target IN LISTS targets)
            get_target_property(type ${target} TYPE)
            if(NOT type MATCHES "^(EXECUTABLE|SHARED_LIBRARY|MODULE_LIBRARY)$")
                continue()
            endif()
            get_target_property(chosen ${target} IMLUI_SKINS_CHOSEN)
            if(chosen OR target IN_LIST waiting)
                continue()
            endif()
            _imlui_links_core(links ${target})
            if(links)
                file(RELATIVE_PATH where ${CMAKE_SOURCE_DIR} ${dir})
                if(where STREQUAL "")
                    set(where ".")
                endif()
                list(APPEND missing "${target} (${where}/CMakeLists.txt)")
                if(NOT first)
                    set(first ${target})
                endif()
            endif()
        endforeach()
    endwhile()
    if(missing)
        list(JOIN missing ", " names)
        _imlui_skins_hint(hint ${first})
        message(FATAL_ERROR "imlui: these programs link imlui but chose no skins: ${names}. ${hint}.")
    endif()
endfunction()

# Defers _imlui_check_skins_chosen for the current directory, once per directory (imluiConfig.cmake, for a
# find_package() outside the top-level directory).
function(_imlui_defer_skins_check)
    get_property(deferred DIRECTORY PROPERTY _IMLUI_SKINS_CHECK_DEFERRED)
    if(NOT deferred AND NOT CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
        set_property(DIRECTORY PROPERTY _IMLUI_SKINS_CHECK_DEFERRED ON)
        cmake_language(DEFER CALL _imlui_check_skins_chosen "${CMAKE_CURRENT_SOURCE_DIR}")
    endif()
endfunction()

if(NOT CMAKE_SCRIPT_MODE_FILE)
    cmake_language(DEFER DIRECTORY ${CMAKE_SOURCE_DIR} CALL _imlui_check_skins_chosen "${CMAKE_SOURCE_DIR}")
endif()

# The features (imlui_feature, imlui_set_features): add-ons a program names or not, whose list _imlui_set_skins writes.
include(${CMAKE_CURRENT_LIST_DIR}/ImluiFeatures.cmake)
