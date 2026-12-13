# The add-ons a program links only when it names them: skins, icon packs (here) and features (ImluiFeatures.cmake,
# included at the end). imlui's own are folders with a CMakeLists.txt under src/imlui/skin/, src/imlui/icons/ and
# src/imlui/features/ (src/CMakeLists.txt adds them); an app declares its own the same way. The API is documented in
# docs/extending.md ("Adding a design", "BASE skins", "Adding an icon pack", "Feature looks"), docs/theming.md and
# docs/features.md:
#
#   imlui_skin(<name> [DIR <dir>] [ICONS <pack>] [BASE <skin>] [TARGET <t>] [MODULE <m>] [ENTRY <e>]
#              [RESOURCES <manifest>] [BASE_DIR <dir>] [LINKS <target>...])
#   imlui_icon_pack(<name> [DIR <dir>] [TARGET <t>] [MODULE <m>] [ENTRY <e>] [RESOURCES <manifest>] [BASE_DIR <dir>]
#                   [LINKS <target>...])
#       An add-on from a folder: <target>_core (its *.cppm) and <target> (its *.cpp and resources.lua), or <target>
#       alone when it has neither; then declared with imlui_add_skin / imlui_add_icon_pack.
#   imlui_add_skin(<name> TARGET <t> MODULE <m> ENTRY <e> [ICONS <pack>] [BASE <skin>])
#   imlui_add_icon_pack(<name> TARGET <t> MODULE <m> ENTRY <e>)
#       The declarations, for an add-on built some other way.
#   imlui_set_skins(<target> <skin>... [ICONS <pack>...])  |  imlui_set_skins(<target> none)
#       Program <target>'s skins (the first: its default design) and icon packs (its skins', then ICONS; `all`: every
#       one). `none`: a program that draws no UI.
#   IMLUI_SKINS, IMLUI_ICONS: what imlui_add_app and imlui_add_ui_tests take without SKINS / ICONS.
#
# How a program gets its add-ons without imlui_core knowing any: imlui_core declares linkedSkins(), linkedIconPacks(),
# linkedFeatures() and the like; the build writes their definitions for each program (imlui_app/<target>/imlui_*.cpp,
# implementation units of those modules) from its choice, and links the chosen targets. A program that links imlui
# without choosing its skins is an error at the end of the configure (_imlui_check_skins_chosen); imlui's link interface
# catches one that check can't see (src/CMakeLists.txt).
include_guard(GLOBAL)

set(IMLUI_SKINS "" CACHE STRING
    "The skins imlui_add_app and imlui_add_ui_tests link when a call gives no SKINS: names (material fluent); empty: none")
set(IMLUI_ICONS "" CACHE STRING
    "The icon packs imlui_add_app links besides its skins' when a call gives no ICONS: none, all, names (material)")

# ====================================================================================== declaring an add-on (any kind)

# Records add-on <name>: in the list <list> (IMLUI_SKINS_DECLARED, IMLUI_ICONS_DECLARED, IMLUI_FEATURES_DECLARED, in
# declaration order), and its <target>, <module> and <entry> in the global properties <prefix>_TARGET_<name>,
# <prefix>_MODULE_<name>, <prefix>_ENTRY_<name>. <declaration>: the rest of its imlui_add_* call, as the installed
# package repeats it (_imlui_write_addons_declarations). A declaration replaces an earlier one of the same name.
function(_imlui_declare_addon list prefix caller name target module entry declaration)
    if(NOT name MATCHES "^[a-z][a-z0-9_]*$" OR name STREQUAL "all" OR name STREQUAL "none")
        message(FATAL_ERROR "${caller}: the name must be lowercase letters, digits and _, and not `all` nor `none` (the "
                            "words SKINS, ICONS and FEATURES take for every one and for no UI)")
    endif()
    if(NOT target OR NOT module OR NOT entry)
        message(FATAL_ERROR "${caller}: TARGET, MODULE and ENTRY are required")
    endif()
    if(NOT TARGET ${target})
        message(FATAL_ERROR "${caller}: ${target} isn't a target")
    endif()
    if(NOT module MATCHES "^[A-Za-z_][A-Za-z0-9_]*(\\.[A-Za-z_][A-Za-z0-9_]*)*$")
        message(FATAL_ERROR "${caller}: MODULE '${module}' isn't a module name")
    endif()
    get_property(declared GLOBAL PROPERTY ${list})
    list(APPEND declared ${name})
    list(REMOVE_DUPLICATES declared)
    set_property(GLOBAL PROPERTY ${list} ${declared})
    set_property(GLOBAL PROPERTY ${prefix}_TARGET_${name} ${target})
    set_property(GLOBAL PROPERTY ${prefix}_MODULE_${name} ${module})
    set_property(GLOBAL PROPERTY ${prefix}_ENTRY_${name} "${entry}")
    set_property(GLOBAL PROPERTY ${prefix}_DECLARATION_${name} "${declaration}")
endfunction()

# For each name of <names>, the module and the entry its declaration recorded under <prefix> (_imlui_declare_addon),
# appended to <imports_var> and <entries_var>, and its target to <targets_var>.
function(_imlui_addon_entries prefix names imports_var entries_var targets_var)
    foreach(name IN LISTS names)
        get_property(target GLOBAL PROPERTY ${prefix}_TARGET_${name})
        get_property(module GLOBAL PROPERTY ${prefix}_MODULE_${name})
        get_property(entry GLOBAL PROPERTY ${prefix}_ENTRY_${name})
        list(APPEND ${imports_var} ${module})
        list(APPEND ${entries_var} "${entry}")
        list(APPEND ${targets_var} ${target})
    endforeach()
    set(${imports_var} ${${imports_var}} PARENT_SCOPE)
    set(${entries_var} "${${entries_var}}" PARENT_SCOPE)
    set(${targets_var} ${${targets_var}} PARENT_SCOPE)
endfunction()

# ======================================================================================= building an add-on by folder

# Whether this call builds one of imlui's own add-ons: src/CMakeLists.txt sets _IMLUI_LIBRARY_SOURCE_DIR for itself
# and the folders below it, so those get imlui's aliases, install rules and file set base (src/, as installed).
function(_imlui_addon_is_own out)
    if(DEFINED _IMLUI_LIBRARY_SOURCE_DIR)
        set(${out} ON PARENT_SCOPE)
    else()
        set(${out} OFF PARENT_SCOPE)
    endif()
endfunction()

# The arguments imlui_skin, imlui_icon_pack and imlui_feature share, parsed into arg_* in the caller, with the defaults
# filled in (DIR and RESOURCES absolute), plus the caller's own <options>, <one> (one-value) and <multi> keywords.
macro(_imlui_parse_addon command name default_target default_module default_entry options one multi)
    cmake_parse_arguments(arg "${options}" "DIR;TARGET;MODULE;ENTRY;RESOURCES;BASE_DIR;${one}" "LINKS;${multi}"
                          ${ARGN})
    if(arg_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "${command}(${name}): unknown arguments ${arg_UNPARSED_ARGUMENTS}")
    endif()
    if(NOT arg_DIR)
        set(arg_DIR ${CMAKE_CURRENT_SOURCE_DIR})
    endif()
    cmake_path(ABSOLUTE_PATH arg_DIR BASE_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} NORMALIZE)
    string(REGEX REPLACE "/$" "" arg_DIR "${arg_DIR}")
    if(NOT IS_DIRECTORY ${arg_DIR})
        message(FATAL_ERROR "${command}(${name}): DIR ${arg_DIR} isn't a folder")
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
        if(DEFINED _IMLUI_LIBRARY_SOURCE_DIR)
            set(arg_BASE_DIR ${_IMLUI_LIBRARY_SOURCE_DIR})
        else()
            set(arg_BASE_DIR ${arg_DIR})
        endif()
    endif()
    cmake_path(ABSOLUTE_PATH arg_BASE_DIR BASE_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} NORMALIZE)
endmacro()

# A static library <target> of the modules <modules> (a module file set based at <base_dir>), linking imlui's modules
# (imlui_core for imlui's own add-ons, imlui::imlui for an app's) and <links>. Built only for a program that links it,
# except imlui's own in an install of imlui (which installs them).
function(_imlui_add_module_target target base_dir modules links own)
    add_library(${target} STATIC)
    target_sources(${target} PUBLIC FILE_SET CXX_MODULES BASE_DIRS ${base_dir} FILES ${modules})
    if(own)
        target_link_libraries(${target} PUBLIC imlui_core ${links})
    else()
        target_link_libraries(${target} PUBLIC imlui::imlui ${links})
    endif()
    # The modules import the imgui wrapper, whose headers imlui_core links privately.
    if(TARGET ext::imgui)
        target_link_libraries(${target} PRIVATE ext::imgui)
    endif()
    target_compile_features(${target} PUBLIC cxx_std_23)
    imlui_set_warnings(${target})
    imlui_set_hardening(${target})
    if(NOT (own AND IMLUI_INSTALL))
        set_target_properties(${target} PROPERTIES EXCLUDE_FROM_ALL ON)
    endif()
endfunction()

# The files target <target> of the add-on <name>: its implementation units <units> and its manifest <resources>
# (embedded as the module imlui.embedded.<name>, or packed into <name>.pak).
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

# imlui's own add-on <target> (its modules in <core>): the alias imlui::<export> and, with IMLUI_INSTALL, its installed
# copy, <core> exported as imlui::<export>, linking imlui::<export>_files (its files, always embedded) when it has any.
# Called from the add-on's folder: CMake records where a module file set is installed only from install rules in the
# target's own directory.
function(_imlui_export_addon export target core units resources)
    add_library(imlui::${export} ALIAS ${target})
    set_property(GLOBAL PROPERTY _IMLUI_ADDON_EXPORT_${export} imlui::${export})
    if(NOT IMLUI_INSTALL)
        return()
    endif()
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
    install(TARGETS ${installed} EXPORT imluiTargets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        FILE_SET CXX_MODULES DESTINATION ${IMLUI_INSTALL_MODULEDIR}
    )
endfunction()

# The targets of the add-on <name> (exported as imlui::<export> when it is imlui's own) from the folder parsed into
# arg_* (_imlui_parse_addon), linking <links>: <target>_core (the modules) and <target> (the *.cpp and the files), or
# <target> alone, holding the modules, when it has neither. A program links <target>.
function(_imlui_add_addon_targets command name export links)
    _imlui_addon_is_own(own)
    file(GLOB modules CONFIGURE_DEPENDS ${arg_DIR}/*.cppm)
    file(GLOB units CONFIGURE_DEPENDS ${arg_DIR}/*.cpp)
    if(NOT modules)
        message(FATAL_ERROR "${command}(${name}): no modules (*.cppm) in ${arg_DIR}")
    endif()
    set(target ${arg_TARGET})
    set(core ${target})
    if(units OR arg_RESOURCES)
        set(core ${target}_core)
    endif()
    # imlui's own archives go where imlui.pak goes: the runtime output folder, else src/'s binary folder.
    if(own AND NOT CMAKE_RUNTIME_OUTPUT_DIRECTORY)
        set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/src)
    endif()
    _imlui_add_module_target(${core} ${arg_BASE_DIR} "${modules}" "${links}" ${own})
    if(NOT core STREQUAL target)
        _imlui_add_addon_files(${target} ${target} "${units}" "${arg_RESOURCES}" ${IMLUI_EMBED_RESOURCES}
                               ${IMLUI_DEV_PATHS})
        target_link_libraries(${target} PUBLIC ${core})
        set_target_properties(${target} PROPERTIES EXCLUDE_FROM_ALL ON)
        if(TARGET imlui_resources_pak_${target}) # a packed build's archive (ImluiResources.cmake)
            set_target_properties(imlui_resources_pak_${target} PROPERTIES EXCLUDE_FROM_ALL ON)
        endif()
    endif()
    if(own)
        _imlui_export_addon(${export} ${target} ${core} "${units}" "${arg_RESOURCES}")
    endif()
endfunction()

# The add-on folders under <dir>: each folder there with a CMakeLists.txt, in name order, in <out> (src/CMakeLists.txt
# adds them and keeps them out of the library's own modules). CONFIGURE_DEPENDS: a folder that gains or loses its
# CMakeLists.txt re-configures.
function(_imlui_addon_folders out dir)
    file(GLOB lists CONFIGURE_DEPENDS ${dir}/*/CMakeLists.txt)
    list(SORT lists)
    list(TRANSFORM lists REPLACE "/CMakeLists.txt$" "")
    set(${out} ${lists} PARENT_SCOPE)
endfunction()

# ================================================================================================ skins and icon packs

function(imlui_add_skin name)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "TARGET;MODULE;ENTRY;ICONS;BASE" "")
    set(caller "imlui_add_skin(${name})")
    if(arg_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "${caller}: unknown arguments ${arg_UNPARSED_ARGUMENTS}")
    endif()
    if(DEFINED arg_ICONS AND NOT arg_ICONS MATCHES "^[a-z][a-z0-9_]*$")
        message(FATAL_ERROR "${caller}: ICONS '${arg_ICONS}' isn't an icon pack name")
    endif()
    # BASE: the skin it builds on, which a feature's look falls back to (docs/extending.md, "BASE skins").
    get_property(declared GLOBAL PROPERTY IMLUI_SKINS_DECLARED)
    if(arg_BASE AND (NOT arg_BASE IN_LIST declared OR arg_BASE STREQUAL name))
        list(REMOVE_ITEM declared ${name})
        list(JOIN declared ", " known)
        message(FATAL_ERROR "${caller}: BASE ${arg_BASE} isn't a skin declared before it (declared: ${known})")
    endif()
    set(declaration "")
    if(arg_ICONS)
        string(APPEND declaration " ICONS ${arg_ICONS}")
    endif()
    if(arg_BASE)
        string(APPEND declaration " BASE ${arg_BASE}")
    endif()
    _imlui_declare_addon(IMLUI_SKINS_DECLARED _IMLUI_SKIN "${caller}" ${name} "${arg_TARGET}" "${arg_MODULE}"
                         "${arg_ENTRY}" "${declaration}")
    set_property(GLOBAL PROPERTY _IMLUI_SKIN_ICONS_${name} "${arg_ICONS}")
    set_property(GLOBAL PROPERTY _IMLUI_SKIN_BASE_${name} "${arg_BASE}")
endfunction()

function(imlui_add_icon_pack name)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "TARGET;MODULE;ENTRY" "")
    set(caller "imlui_add_icon_pack(${name})")
    if(arg_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "${caller}: unknown arguments ${arg_UNPARSED_ARGUMENTS}")
    endif()
    _imlui_declare_addon(IMLUI_ICONS_DECLARED _IMLUI_ICONS "${caller}" ${name} "${arg_TARGET}" "${arg_MODULE}"
                         "${arg_ENTRY}" "")
endfunction()

# imlui's own skins: imlui.skin.<name>.linked, imlui::<name>::linkedSkin; an app's: <name>.skin, ::<name>::linkedSkin
# (qualified from the global namespace: the generated list is in namespace imlui, where a skin named like one of imlui's
# namespaces would find that one first).
function(imlui_skin name)
    _imlui_addon_is_own(own)
    if(own)
        _imlui_parse_addon(imlui_skin ${name} imlui_skin_${name} imlui.skin.${name}.linked imlui::${name}::linkedSkin
                           "" "ICONS;BASE" "" ${ARGN})
    else()
        _imlui_parse_addon(imlui_skin ${name} imlui_skin_${name} ${name}.skin ::${name}::linkedSkin
                           "" "ICONS;BASE" "" ${ARGN})
    endif()
    # BASE: the skin it builds on, whose modules (and files) its own link, and whose feature looks it inherits.
    set(links ${arg_LINKS})
    set(extra "")
    if(arg_BASE)
        get_property(base_target GLOBAL PROPERTY _IMLUI_SKIN_TARGET_${arg_BASE})
        if(NOT base_target)
            get_property(declared GLOBAL PROPERTY IMLUI_SKINS_DECLARED)
            list(JOIN declared ", " known)
            message(FATAL_ERROR "imlui_skin(${name}): BASE ${arg_BASE} isn't a skin declared before it "
                                "(declared: ${known})")
        endif()
        # imlui's own links the modules alone, what an installed package exports: the program links the files too
        # (_imlui_skin_bases finds the base by its name).
        if(own AND TARGET ${base_target}_core)
            set(base_target ${base_target}_core)
        endif()
        list(APPEND links ${base_target})
        list(APPEND extra BASE ${arg_BASE})
    endif()
    if(DEFINED arg_ICONS)
        list(APPEND extra ICONS ${arg_ICONS})
    endif()
    _imlui_add_addon_targets(imlui_skin ${name} skin_${name} "${links}")
    imlui_add_skin(${name} TARGET ${arg_TARGET} MODULE ${arg_MODULE} ENTRY ${arg_ENTRY} ${extra})
endfunction()

# imlui's own packs: imlui.icons.<name>.linked, imlui::<name>_icons::linkedIconPack; an app's: <name>.icons,
# ::<name>::linkedIconPack.
function(imlui_icon_pack name)
    _imlui_addon_is_own(own)
    if(own)
        _imlui_parse_addon(imlui_icon_pack ${name} imlui_icons_${name} imlui.icons.${name}.linked
                           imlui::${name}_icons::linkedIconPack "" "" "" ${ARGN})
    else()
        _imlui_parse_addon(imlui_icon_pack ${name} imlui_icons_${name} ${name}.icons ::${name}::linkedIconPack
                           "" "" "" ${ARGN})
    endif()
    _imlui_add_addon_targets(imlui_icon_pack ${name} icons_${name} "${arg_LINKS}")
    imlui_add_icon_pack(${name} TARGET ${arg_TARGET} MODULE ${arg_MODULE} ENTRY ${arg_ENTRY})
endfunction()

# The skin <name> and the skins it builds on (BASE, then that one's BASE...), in <out>.
function(_imlui_skin_chain out name)
    set(chain "")
    set(skin ${name})
    while(skin AND NOT skin IN_LIST chain)
        list(APPEND chain ${skin})
        get_property(skin GLOBAL PROPERTY _IMLUI_SKIN_BASE_${skin})
    endwhile()
    set(${out} ${chain} PARENT_SCOPE)
endfunction()

# The targets the link items <items> reach, aliases resolved, in <out>: each item's target and, through
# INTERFACE_LINK_LIBRARIES, the targets it passes on; with <deep>, also every non-imported target's own LINK_LIBRARIES.
# A generator expression other than $<LINK_ONLY:...> is skipped.
function(_imlui_reached_targets out deep)
    set(queue ${ARGN})
    set(seen "")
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
        set(properties INTERFACE_LINK_LIBRARIES)
        get_target_property(type ${item} TYPE)
        get_target_property(imported ${item} IMPORTED)
        if(deep AND NOT type STREQUAL "INTERFACE_LIBRARY" AND NOT imported)
            list(APPEND properties LINK_LIBRARIES)
        endif()
        foreach(property IN LISTS properties)
            get_target_property(links ${item} ${property})
            if(links)
                list(APPEND queue ${links})
            endif()
        endforeach()
    endwhile()
    set(${out} ${seen} PARENT_SCOPE)
endfunction()

# The declared skins that the skins <names> link (through their targets) without being among them, in <out>, in
# declaration order: a skin that derives from another (BASE, or LINKS imlui::skin_material) needs that skin's files (its
# fonts), not its design.
function(_imlui_skin_bases out names)
    set(starts "")
    foreach(skin IN LISTS names)
        _imlui_skin_chain(chain ${skin})
        foreach(link IN LISTS chain)
            get_property(target GLOBAL PROPERTY _IMLUI_SKIN_TARGET_${link})
            list(APPEND starts ${target})
        endforeach()
    endforeach()
    _imlui_reached_targets(reached ON ${starts})
    get_property(declared GLOBAL PROPERTY IMLUI_SKINS_DECLARED)
    set(bases "")
    foreach(skin IN LISTS declared)
        get_property(target GLOBAL PROPERTY _IMLUI_SKIN_TARGET_${skin})
        if(skin IN_LIST names OR NOT TARGET "${target}")
            continue()
        endif()
        get_target_property(aliased ${target} ALIASED_TARGET)
        if(aliased)
            set(target ${aliased})
        endif()
        if(target IN_LIST reached)
            list(APPEND bases ${skin})
        endif()
    endforeach()
    set(${out} ${bases} PARENT_SCOPE)
endfunction()

# The fix every "no skin chosen" error shows, for <target>.
function(_imlui_skins_hint out target)
    get_property(declared GLOBAL PROPERTY IMLUI_SKINS_DECLARED)
    list(JOIN declared ", " known)
    string(CONCAT hint "Every program that links imlui names the skins it draws with, the first being its default "
                       "design: imlui_add_app(${target} <sources> BACKENDS gui SKINS material), or after add_executable "
                       "imlui_set_skins(${target} material) (skins declared: ${known}; docs/getting-started.md); "
                       "an app's UI tests take the app's with imlui_add_ui_tests(${target} APP <app>), and a program "
                       "that draws no UI chooses imlui_set_skins(${target} none)")
    set(${out} "${hint}" PARENT_SCOPE)
endfunction()

# The declared skin names <skins> (each once, in order), in <out>. None is an error, and so is `none` (only
# imlui_set_skins takes it, for a program that draws no UI).
function(_imlui_resolve_skins out caller target skins)
    get_property(declared GLOBAL PROPERTY IMLUI_SKINS_DECLARED)
    list(JOIN declared ", " known)
    set(names "")
    foreach(skin IN LISTS skins)
        if(skin STREQUAL "")
            continue()
        elseif(skin STREQUAL "none")
            message(FATAL_ERROR "${caller}: SKINS none is only for a program that draws no UI, made with "
                                "add_executable (or add_library SHARED) and imlui_set_skins(<target> none); an app "
                                "and its UI tests draw, so they name their skins (e.g. SKINS material)")
        elseif(NOT skin IN_LIST declared)
            message(FATAL_ERROR "${caller}: no skin '${skin}' (declared with imlui_add_skin: ${known})")
        endif()
        list(APPEND names ${skin})
    endforeach()
    list(REMOVE_DUPLICATES names)
    if(NOT names)
        _imlui_skins_hint(hint ${target})
        message(FATAL_ERROR "${caller}: no skin chosen. ${hint}.")
    endif()
    set(${out} ${names} PARENT_SCOPE)
endfunction()

# The icon packs a program links (each once), in <out>: those of the declared skins <skins>, in their order, then the
# packs <icons> (`all`: every declared one, in declaration order). That order is the one a plain icon name tries the
# packs in. An unknown pack is an error, and so is none at all: every icon would draw as a placeholder.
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
        if(pack STREQUAL "")
            continue()
        elseif(pack STREQUAL "all")
            list(APPEND wanted ${declared})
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
    list(REMOVE_DUPLICATES wanted)
    set(${out} ${wanted} PARENT_SCOPE)
endfunction()

function(imlui_set_skins target)
    if(NOT TARGET ${target})
        message(FATAL_ERROR "imlui_set_skins(${target}): no such target")
    endif()
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "" "ICONS")
    _imlui_set_skins(${target} "imlui_set_skins(${target})" ${CMAKE_CURRENT_BINARY_DIR} "${arg_UNPARSED_ARGUMENTS}"
                     "${arg_ICONS}")
endfunction()

# imlui_set_skins' work for <target>: its skins <skins> (`none`, or names) and packs <icons>, its generated units in
# <binary_dir>/imlui_app/<target>/ (a UI test program that waited for its app chooses later, in the app's scope, but
# keeps its own folder).
function(_imlui_set_skins target caller binary_dir skins icons)
    _imlui_check_program(${target} "${caller}" "skins")
    get_target_property(chosen ${target} IMLUI_SKINS_CHOSEN)
    if(chosen)
        message(FATAL_ERROR "${caller}: its skins are already chosen (imlui_add_app's SKINS, imlui_add_ui_tests, or an "
                            "earlier imlui_set_skins)")
    endif()
    if("none" IN_LIST skins)
        # A program that links imlui and draws no UI (a parser's tests, a command-line tool): no skin and no pack, so a
        # frame or a theme it applies is an error at run time (imlui.skin.registry), not a crash.
        set(others ${skins})
        list(REMOVE_ITEM others none "")
        if(others)
            list(JOIN others ", " others)
            message(FATAL_ERROR "${caller}: `none` (a program that draws no UI) with skins (${others}): name the skins "
                                "the program draws with, or `none` alone")
        endif()
        if(icons)
            message(FATAL_ERROR "${caller}: `none` (a program that draws no UI) with ICONS ${icons}: a program with no "
                                "skin draws no icons")
        endif()
        set(names none)
        set(packs "")
    else()
        _imlui_resolve_skins(names "${caller}" ${target} "${skins}")
        _imlui_resolve_icons(packs "${caller}" "${names}" "${icons}")
    endif()
    set_target_properties(${target} PROPERTIES IMLUI_SKINS_CHOSEN ON IMLUI_SKINS "${names}" IMLUI_ICONS "${packs}"
                                               _IMLUI_APP_FOLDER ${binary_dir}/imlui_app/${target})
    _imlui_update_program(${target})
    _imlui_skins_chosen_for_waiting(${target})
endfunction()

# Fails unless <target> is a program (an executable, a shared library): what chooses <what> where it is linked.
function(_imlui_check_program target caller what)
    get_target_property(type ${target} TYPE)
    if(NOT type MATCHES "^(EXECUTABLE|SHARED_LIBRARY|MODULE_LIBRARY)$")
        message(FATAL_ERROR "${caller}: only a program (an executable, a shared library) chooses ${what}, not a "
                            "${type}: the choice is made where the program is linked")
    endif()
endfunction()

# ======================================================================================= a program's generated units

# <out> += the function `std::span<const <type>> <function>()` returning the array <variable> of the entries <ARGN>, for
# a generated unit (_imlui_write_unit). `static const`, not constexpr: an entry may be a call.
function(_imlui_span_function out function type variable)
    list(LENGTH ARGN count)
    list(JOIN ARGN ", " entries)
    string(APPEND ${out} "
std::span<const ${type}> ${function}() {
    static const std::array<${type}, ${count}> ${variable}{${entries}};
    return ${variable};
}
")
    set(${out} "${${out}}" PARENT_SCOPE)
endfunction()

# Writes <file>, a generated implementation unit of <module> (said in its first line: <comment>) that imports
# <imports> and defines <functions> (_imlui_span_function) in namespace <namespace>. Only when its text changed, so a
# re-configure doesn't rebuild the program.
function(_imlui_write_unit file comment module namespace imports functions)
    set(text "// Generated by imlui's build (cmake/ImluiSkins.cmake): ${comment}. Do not edit.\nmodule ${module};\n\n")
    string(APPEND text "import std;\n\n")
    list(REMOVE_DUPLICATES imports)
    foreach(import IN LISTS imports)
        string(APPEND text "import ${import};\n")
    endforeach()
    string(APPEND text "\nnamespace ${namespace} {\n${functions}\n} // namespace ${namespace}\n")
    string(ASCII 1 semicolon) # a ; in an entry (a feature's description), kept out of the lists until here
    string(REPLACE "${semicolon}" ";" text "${text}")
    set(old "")
    if(EXISTS ${file})
        file(READ ${file} old)
    endif()
    if(NOT old STREQUAL text)
        file(WRITE ${file} "${text}")
    endif()
endfunction()

# Program <target>'s generated units and links, from its choice (IMLUI_SKINS, IMLUI_ICONS, and the features'
# _imlui_feature_units adds), written again whenever the choice changes; what wasn't linked yet is linked. Nothing before
# its skins are chosen (that sets its folder). The programs that take its choice (imlui_add_ui_tests' APP) follow.
function(_imlui_update_program target)
    get_target_property(folder ${target} _IMLUI_APP_FOLDER)
    if(NOT folder)
        return()
    endif()
    get_target_property(skins ${target} IMLUI_SKINS)
    get_target_property(packs ${target} IMLUI_ICONS)
    if(skins STREQUAL "none")
        set(skins "")
    endif()
    # The skins, and the skins their targets link without being chosen (their files come with them, linkedBaseSkins()).
    _imlui_skin_bases(bases "${skins}")
    set(imports "")
    set(entries "")
    set(skin_targets "")
    _imlui_addon_entries(_IMLUI_SKIN "${skins}" imports entries skin_targets)
    set(base_entries "")
    _imlui_addon_entries(_IMLUI_SKIN "${bases}" imports base_entries skin_targets)
    set(functions "")
    _imlui_span_function(functions linkedSkins LinkedSkin skins ${entries})
    _imlui_span_function(functions linkedBaseSkins LinkedSkin skins ${base_entries})
    list(JOIN skins ", " listed)
    _imlui_write_unit(${folder}/imlui_skins.cpp "the skins ${target} links (${listed})" imlui.skin.linked imlui
                      "${imports}" "${functions}")
    set(imports "")
    set(entries "")
    set(icon_targets "")
    _imlui_addon_entries(_IMLUI_ICONS "${packs}" imports entries icon_targets)
    set(functions "")
    _imlui_span_function(functions linkedIconPacks LinkedIconPack packs ${entries})
    list(JOIN packs ", " listed)
    _imlui_write_unit(${folder}/imlui_icons.cpp "the icon packs ${target} links (${listed})"
                      imlui.theme.linked_icons imlui "${imports}" "${functions}")
    # The features, their looks for these skins and their options (ImluiFeatures.cmake): more units, more targets.
    _imlui_feature_units(${target} ${folder} feature_targets feature_sources)

    get_target_property(linked ${target} _IMLUI_LINKED)
    if(NOT linked)
        set(linked "")
        target_sources(${target} PRIVATE ${folder}/imlui_skins.cpp ${folder}/imlui_icons.cpp)
    endif()
    get_target_property(added ${target} _IMLUI_ADDED_SOURCES)
    if(NOT added)
        set(added "")
    endif()
    foreach(source IN LISTS feature_sources)
        if(NOT source IN_LIST added)
            target_sources(${target} PRIVATE ${source})
            list(APPEND added ${source})
        endif()
    endforeach()
    set(new ${skin_targets} ${icon_targets} ${feature_targets})
    if(linked)
        list(REMOVE_ITEM new ${linked})
    endif()
    if(new)
        target_link_libraries(${target} PRIVATE ${new})
    endif()
    list(APPEND linked ${new} "-") # never empty: the property also says the sources are added
    list(REMOVE_DUPLICATES linked)
    set_target_properties(${target} PROPERTIES _IMLUI_LINKED "${linked}" _IMLUI_ADDED_SOURCES "${added}"
                          _IMLUI_SKIN_TARGETS "${skin_targets}" _IMLUI_ICON_TARGETS "${icon_targets}"
                          _IMLUI_FEATURE_TARGETS "${feature_targets}")
    get_target_property(followers ${target} _IMLUI_FOLLOWERS)
    if(NOT followers)
        return()
    endif()
    foreach(follower IN LISTS followers)
        _imlui_copy_choice(${follower} ${target})
        _imlui_update_program(${follower})
    endforeach()
endfunction()

# ======================================================================== UI tests that take their app's choice (APP)

# imlui_add_ui_tests(<target> APP <app>): <target> takes <app>'s skins, packs, features and feature options, now when
# <app> has chosen its skins, else the moment it does (_imlui_skins_chosen_for_waiting), so <app> may be made later, in
# another directory. Either way <target> chooses in a scope that sees the skins' targets: the call's or the app's, never
# the top-level directory's, which doesn't see imported targets of an imlui found in a subdirectory. It follows the
# app's later choices too (a feature named after the skins).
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

# <target> (_IMLUI_SKINS_APP set, its app having chosen) takes its app's choice; an app that chose `none` is an error.
function(_imlui_take_app_skins target)
    get_target_property(app ${target} _IMLUI_SKINS_APP)
    get_target_property(binary_dir ${target} _IMLUI_SKINS_APP_DIR)
    get_target_property(aliased ${app} ALIASED_TARGET)
    if(aliased)
        set(app ${aliased})
    endif()
    get_target_property(skins ${app} IMLUI_SKINS)
    get_target_property(icons ${app} IMLUI_ICONS)
    set(caller "imlui_add_ui_tests(${target} APP ${app})")
    if(skins STREQUAL "none")
        message(FATAL_ERROR "${caller}: ${app} chose SKINS none, a program that draws no UI: its UI tests would have no "
                            "skin to draw with")
    endif()
    set_target_properties(${target} PROPERTIES _IMLUI_FEATURES_APP ${app}) # the app checks its scripts, not its UI tests
    set_property(TARGET ${app} APPEND PROPERTY _IMLUI_FOLLOWERS ${target})
    _imlui_copy_choice(${target} ${app})
    # The app's packs, in its order: its skins' packs come first in both, so the order and the list are the same.
    _imlui_set_skins(${target} "${caller}" ${binary_dir} "${skins}" "${icons}")
endfunction()

# <target> takes <app>'s backends, features and feature options (their properties: ImluiFeatures.cmake).
function(_imlui_copy_choice target app)
    foreach(property IN ITEMS IMLUI_BACKENDS IMLUI_FEATURES_CHOSEN IMLUI_FEATURES _IMLUI_FEATURE_OPTIONS)
        get_target_property(value ${app} ${property})
        if(value)
            set_target_properties(${target} PROPERTIES ${property} "${value}")
        endif()
    endforeach()
    get_target_property(options ${app} _IMLUI_FEATURE_OPTIONS)
    foreach(option IN LISTS options)
        string(REPLACE "." "_" option ${option})
        get_target_property(value ${app} IMLUI_FEATURE_OPTION_${option})
        set_target_properties(${target} PROPERTIES IMLUI_FEATURE_OPTION_${option} "${value}")
    endforeach()
endfunction()

# <chosen> just chose its skins: the UI test programs waiting for them (APP <chosen>, or an alias of it) take them, in
# this scope; those waiting for one of them follow (_imlui_set_skins calls this again).
function(_imlui_skins_chosen_for_waiting chosen)
    get_property(waiting GLOBAL PROPERTY _IMLUI_SKINS_FROM_APP)
    set(ready "")
    foreach(target IN LISTS waiting)
        get_target_property(app ${target} _IMLUI_SKINS_APP)
        if(TARGET ${app})
            get_target_property(aliased ${app} ALIASED_TARGET)
            if(app STREQUAL chosen OR aliased STREQUAL chosen)
                list(APPEND ready ${target})
            endif()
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

# ============================================================== the end of the configure: every program chose its skins

# The targets that are imlui's library (src/CMakeLists.txt: imlui; an install's imluiConfig.cmake: imlui::imlui).
function(_imlui_set_core_target target)
    set_property(GLOBAL APPEND PROPERTY _IMLUI_CORE_TARGETS ${target})
endfunction()

# At the end of directory <root>'s configure: every executable and shared library of <root> and below that links imlui
# must have chosen its skins. One error names them all. The top-level directory's check covers the whole build but the
# programs that link an installed imlui found by a find_package() in a subdirectory, whose imported targets are seen
# only there: imluiConfig.cmake defers a check of that directory too (_imlui_defer_skins_check).
function(_imlui_check_skins_chosen root)
    if(root STREQUAL CMAKE_SOURCE_DIR)
        _imlui_report_waiting_for_app() # a subdirectory's check leaves the waiting ones out: their app may come later
    endif()
    get_property(waiting GLOBAL PROPERTY _IMLUI_SKINS_FROM_APP)
    get_property(cores GLOBAL PROPERTY _IMLUI_CORE_TARGETS)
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
            get_target_property(chosen ${target} IMLUI_SKINS_CHOSEN)
            if(NOT type MATCHES "^(EXECUTABLE|SHARED_LIBRARY|MODULE_LIBRARY)$" OR chosen OR target IN_LIST waiting)
                continue()
            endif()
            get_target_property(links ${target} LINK_LIBRARIES)
            if(NOT links)
                continue()
            endif()
            _imlui_reached_targets(reached OFF ${links})
            set(found "")
            foreach(core IN LISTS cores)
                if(core IN_LIST reached)
                    set(found ON)
                endif()
            endforeach()
            if(found)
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

# ======================================================================== what the installed package declares

# Writes <file> (imluiAddons.cmake, which imluiConfig.cmake includes): imlui's own add-ons, declared as the installed
# package names them: the icon packs, the skins, then the features with their permissions, Java sides, options, looks
# and backend parts (_imlui_feature_declarations).
function(_imlui_write_addons_declarations file)
    set(text "# Generated by imlui's build (cmake/ImluiSkins.cmake): imlui's add-ons, as installed. Do not edit.\n")
    foreach(kind IN ITEMS "icon_pack;ICONS;_IMLUI_ICONS;icons" "skin;SKINS;_IMLUI_SKIN;skin"
                          "feature;FEATURES;_IMLUI_FEATURE;feature")
        list(GET kind 0 command)
        list(GET kind 1 list)
        list(GET kind 2 prefix)
        list(GET kind 3 export)
        get_property(names GLOBAL PROPERTY IMLUI_${list}_DECLARED)
        foreach(name IN LISTS names)
            get_property(target GLOBAL PROPERTY _IMLUI_ADDON_EXPORT_${export}_${name})
            if(NOT target)
                continue()
            endif()
            get_property(module GLOBAL PROPERTY ${prefix}_MODULE_${name})
            get_property(entry GLOBAL PROPERTY ${prefix}_ENTRY_${name})
            get_property(declaration GLOBAL PROPERTY ${prefix}_DECLARATION_${name})
            string(APPEND text "imlui_add_${command}(${name} TARGET ${target} MODULE ${module} ENTRY ${entry}"
                               "${declaration})\n")
        endforeach()
    endforeach()
    _imlui_feature_declarations(text)
    file(CONFIGURE OUTPUT ${file} CONTENT "${text}" @ONLY)
endfunction()

# The features: add-ons a program names or not, whose units _imlui_update_program writes.
include(${CMAKE_CURRENT_LIST_DIR}/ImluiFeatures.cmake)
