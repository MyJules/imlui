# Which skins and icon packs a program links (docs/theming.md, "Designs" and "Icons"; docs/extending.md, "Adding a
# design" and "Adding an icon pack"). Material's skin is part of the library and always there. Every other skin is an
# add-on: a CMake target with the skin's modules and files, which a program links only when it chooses it, so a program
# that doesn't use a skin carries neither its code nor its fonts. Every icon pack is an add-on too, Material Icons
# included: a program links the packs of the skins it chooses and those it adds, so an icon font it doesn't draw with
# neither grows it nor is mounted. imlui ships one add-on skin, Fluent (imlui_skin_fluent, alias imlui::skin_fluent:
# src/imlui/skin/fluent/CMakeLists.txt), and two packs, material and fluent (imlui_icons_material and
# imlui_icons_fluent, aliases imlui::icons_material and imlui::icons_fluent: src/imlui/icons/CMakeLists.txt); an app or
# a third party declares its own the same way. imlui's CMakeLists.txt includes this file, and so does the installed
# package's imluiConfig.cmake.
#
# How a program gets its skins and packs, without imlui_core knowing any: imlui.skin.linked declares linkedSkins(), the
# list the skin registry registers at start, and imlui.theme.linked_icons linkedIconPacks(), the packs imlui.theme.icons
# draws with. The build generates their definitions for each program, two implementation units of those modules that
# name the chosen skins' and packs' entries, linked with their targets (imlui_set_skins). A program that chooses none
# (a plain add_executable linking imlui::imlui) links imlui_skins_default instead, the same units for every skin and
# pack imlui ships, as an object (always linked, ahead of the libraries): imlui::imlui links it unless the program's
# IMLUI_SKINS_CHOSEN property is set (a generator expression evaluated for the program being linked). So each program
# links exactly one definition of each, and only what it lists; nothing relies on a static initializer that the linker
# would drop from a static library.
#
#   imlui_add_skin(<name> TARGET <target> MODULE <module> ENTRY <expression> [ICONS <pack>])
#
#     Declares the add-on skin <name> (the name SKINS takes, lowercase letters, digits and _; by convention the design
#     name it registers): <target> is what a program that chooses it links (its modules and its files), <module> the
#     C++ module that declares its entry, and <expression> the entry, an imlui::LinkedSkin (imlui.skin.linked): its
#     name and the functions that register it (registerSkin(name, design, factory)) and give its resource packages.
#     ICONS: the icon pack it draws with (its design's Design::iconPack), which a program that chooses the skin links
#     too; a pack declared with imlui_add_icon_pack, before or after this call. Without it the skin names no pack and
#     draws with whatever packs the program links; a program whose skins name none and whose ICONS add none links
#     `material` (Material's controls are the core's), with a configure message. imlui declares `fluent` (TARGET imlui_skin_fluent,
#     MODULE imlui.skin.fluent.linked, ENTRY imlui::fluent::linkedSkin, ICONS fluent); Material's skin, built in,
#     draws with `material`. A declaration replaces an earlier one of the same name.
#
#   imlui_add_icon_pack(<name> TARGET <target> MODULE <module> ENTRY <expression>)
#
#     Declares the icon pack <name> (the name ICONS takes, lowercase letters, digits and _, not `all`; the pack's
#     IconPack::name, what a qualified icon name "<name>:home" names): <target> is what a program that links it links
#     (its font, codepoints and license as a resource manifest of their own, and the module), <module> the C++ module
#     that declares its entry, and <expression> the entry, an imlui::LinkedIconPack (imlui.theme.linked_icons): its
#     name and the functions that describe it (an imlui::IconPack) and give its resource packages. imlui declares
#     `material` (TARGET imlui_icons_material, MODULE imlui.icons.material.linked,
#     ENTRY imlui::material_icons::linkedIconPack) and `fluent` (imlui_icons_fluent, imlui.icons.fluent.linked,
#     imlui::fluent_icons::linkedIconPack). A declaration replaces an earlier one of the same name.
#
#   imlui_set_skins(<target> [<skin>...] [ICONS <pack>...])
#
#     The add-on skins and the icon packs executable (or shared library) <target> links. Skins: each a name declared
#     with imlui_add_skin, `material`, or `all` (every skin declared so far: imlui's, then the app's own declared
#     before this call). Material's skin is always there, so `imlui_set_skins(app material)` and
#     `imlui_set_skins(app)` both mean Material only; naming it (or `all`, or no skin at all) links its pack,
#     `material`. Packs: those of the skins listed (`imlui_set_skins(app fluent)`: `fluent` alone, so Material's
#     design, still there, draws with Fluent's glyphs), then ICONS, each a name declared with imlui_add_icon_pack or
#     `all` (every pack declared so far). `imlui_set_skins(app fluent ICONS material)` links both, as every program
#     did before packs were add-ons: Fluent's design falls back to Material Icons for the names its pack doesn't map.
#     The program lists its packs in the order they were declared (imlui's material, fluent, then the app's own).
#     Generates imlui_app/<target>/imlui_skins.cpp and imlui_icons.cpp in the current binary dir (the definitions of
#     linkedSkins() and linkedIconPacks()), adds them to <target>, links the skins' and packs' targets, and sets
#     <target>'s properties IMLUI_SKINS_CHOSEN (ON: imlui::imlui then links no default), IMLUI_SKINS (the skin
#     names) and IMLUI_ICONS (the pack names). Once per target. imlui_add_app calls it (its SKINS and ICONS, default
#     IMLUI_SKINS and IMLUI_ICONS); a program made with add_executable may call it too.
#
#   IMLUI_SKINS   cache variable: the skins imlui_add_app links when a call gives no SKINS (default `all`). It doesn't
#                 change a program that chooses none, nor imlui's tests, which always link every skin.
#   IMLUI_ICONS   cache variable: the packs imlui_add_app links besides its skins' when a call gives no ICONS (default
#                 none: the skins' packs alone; `all`: every pack).
include_guard(GLOBAL)

set(IMLUI_SKINS "all" CACHE STRING
    "The add-on skins imlui_add_app links when a call gives no SKINS: all, names (fluent), material (Material only)")
set(IMLUI_ICONS "" CACHE STRING
    "The icon packs imlui_add_app links besides its skins' when a call gives no ICONS: none, all, names (material)")

# Material's skin is built in; this is the pack it draws with (material::design()'s Design::iconPack).
set_property(GLOBAL PROPERTY _IMLUI_SKIN_ICONS_material material)

function(imlui_add_skin name)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "TARGET;MODULE;ENTRY;ICONS" "")
    set(caller "imlui_add_skin(${name})")
    if(arg_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "${caller}: unknown arguments ${arg_UNPARSED_ARGUMENTS}")
    endif()
    if(NOT name MATCHES "^[a-z][a-z0-9_]*$" OR name STREQUAL "all" OR name STREQUAL "material")
        message(FATAL_ERROR "${caller}: the name must be lowercase letters, digits and _, and not `all` or `material`")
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

# The declared skin names <skins> (`all` expanded, `material` dropped, each once, in order), in <out>.
function(_imlui_resolve_skins out caller skins)
    get_property(declared GLOBAL PROPERTY IMLUI_SKINS_DECLARED)
    set(names "")
    foreach(skin IN LISTS skins)
        if(skin STREQUAL "all")
            list(APPEND names ${declared})
        elseif(skin STREQUAL "material" OR skin STREQUAL "")
            continue()
        elseif(skin IN_LIST declared)
            list(APPEND names ${skin})
        else()
            list(JOIN declared ", " known)
            message(FATAL_ERROR "${caller}: no skin '${skin}' (declared with imlui_add_skin: ${known}; also `all` "
                                "and `material`)")
        endif()
    endforeach()
    list(REMOVE_DUPLICATES names)
    set(${out} ${names} PARENT_SCOPE)
endfunction()

# Writes <file>, the definition of linkedSkins() for the declared skins <names>, and sets <out> to their targets.
# file(CONFIGURE) writes only when the text changed, so a re-configure doesn't rebuild the program.
function(_imlui_write_skins_source out file label names)
    set(imports "")
    set(entries "")
    set(targets "")
    foreach(name IN LISTS names)
        get_property(target GLOBAL PROPERTY _IMLUI_SKIN_TARGET_${name})
        get_property(module GLOBAL PROPERTY _IMLUI_SKIN_MODULE_${name})
        get_property(entry GLOBAL PROPERTY _IMLUI_SKIN_ENTRY_${name})
        string(APPEND imports "import ${module};\n")
        list(APPEND entries "${entry}")
        list(APPEND targets ${target})
    endforeach()
    list(LENGTH names count)
    list(JOIN entries ", " entries)
    list(JOIN names ", " listed)
    if(NOT listed)
        set(listed "none (Material only)")
    endif()
    # `static const`, not constexpr: an entry may be a call. An implementation unit of imlui.skin.linked, compiled
    # into the program (or imlui_skins_default), as default_config.cpp is an implementation unit compiled outside
    # imlui_core.
    file(CONFIGURE OUTPUT ${file} CONTENT [=[
// Generated by cmake/ImluiSkins.cmake for @label@: the add-on skins it links, @listed@. Do not edit.
module imlui.skin.linked;

import std;

@imports@
namespace imlui {

std::span<const LinkedSkin> linkedSkins() {
    static const std::array<LinkedSkin, @count@> skins{@entries@};
    return skins;
}

} // namespace imlui
]=] @ONLY)
    set(${out} ${targets} PARENT_SCOPE)
endfunction()

# The icon packs a program links (each once, in the order they were declared), in <out>: those of the skins <skins>
# (as imlui_set_skins takes them: `all`, `material`, names; none at all means Material only) and the packs <icons>
# (`all`, names). A skin's pack that isn't declared is an error, as an unknown name is.
function(_imlui_resolve_icons out caller skins icons)
    get_property(declared GLOBAL PROPERTY IMLUI_ICONS_DECLARED)
    list(JOIN declared ", " known)
    set(wanted "")
    set(skin_list ${skins}) # unquoted: an empty item (`SKINS ""`) goes
    if(NOT skin_list) # Material only
        set(skin_list material)
    endif()
    foreach(skin IN LISTS skin_list)
        set(of ${skin})
        if(skin STREQUAL "all")
            get_property(of GLOBAL PROPERTY IMLUI_SKINS_DECLARED)
            list(PREPEND of material)
        endif()
        foreach(name IN LISTS of)
            get_property(pack GLOBAL PROPERTY _IMLUI_SKIN_ICONS_${name})
            if(pack AND NOT pack IN_LIST declared)
                message(FATAL_ERROR "${caller}: skin '${name}' draws with the icon pack '${pack}', which isn't "
                                    "declared (imlui_add_icon_pack: ${known})")
            endif()
            list(APPEND wanted ${pack})
        endforeach()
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
    # Skins that name no pack (imlui_add_skin without ICONS) and no ICONS: the controls would draw every icon as a
    # placeholder. Material's controls are in the core, so its pack is what they need.
    if(NOT wanted AND "material" IN_LIST declared)
        list(JOIN skin_list ", " chosen)
        message(STATUS "${caller}: the skins chosen (${chosen}) name no icon pack and ICONS adds none, so the program "
                       "links the icon pack 'material' for the controls' icons (give the skin ICONS, or the program "
                       "ICONS, to choose another)")
        list(APPEND wanted material)
    endif()
    set(names "")
    foreach(pack IN LISTS declared)
        if(pack IN_LIST wanted)
            list(APPEND names ${pack})
        endif()
    endforeach()
    set(${out} ${names} PARENT_SCOPE)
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
    if(NOT listed)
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
    get_target_property(type ${target} TYPE)
    if(NOT type MATCHES "^(EXECUTABLE|SHARED_LIBRARY|MODULE_LIBRARY)$")
        message(FATAL_ERROR "${caller}: only a program (an executable, a shared library) chooses skins, not a "
                            "${type}: the choice is made where the program is linked")
    endif()
    get_target_property(chosen ${target} IMLUI_SKINS_CHOSEN)
    if(chosen)
        message(FATAL_ERROR "${caller}: its skins are already chosen (imlui_add_app's SKINS, or an earlier "
                            "imlui_set_skins)")
    endif()
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "" "ICONS")
    _imlui_resolve_skins(names "${caller}" "${arg_UNPARSED_ARGUMENTS}")
    _imlui_resolve_icons(packs "${caller}" "${arg_UNPARSED_ARGUMENTS}" "${arg_ICONS}")
    set(folder ${CMAKE_CURRENT_BINARY_DIR}/imlui_app/${target})
    _imlui_write_skins_source(targets ${folder}/imlui_skins.cpp ${target} "${names}")
    _imlui_write_icons_source(icon_targets ${folder}/imlui_icons.cpp ${target} "${packs}")
    target_sources(${target} PRIVATE ${folder}/imlui_skins.cpp ${folder}/imlui_icons.cpp)
    target_link_libraries(${target} PRIVATE ${targets} ${icon_targets})
    set_target_properties(${target} PROPERTIES IMLUI_SKINS_CHOSEN ON IMLUI_SKINS "${names}" IMLUI_ICONS "${packs}"
                                               _IMLUI_SKIN_TARGETS "${targets}" _IMLUI_ICON_TARGETS "${icon_targets}")
endfunction()

# Adds the object library <target> with the definitions of linkedSkins() and linkedIconPacks() for every skin and pack
# declared so far (imlui's own): what a program that chooses no skins links (src/CMakeLists.txt: its object, and the
# skins' and packs' targets), and sets <out> to those targets.
function(_imlui_add_default_skins out target)
    _imlui_resolve_skins(names "imlui (${target})" all)
    _imlui_resolve_icons(packs "imlui (${target})" all all)
    set(folder ${CMAKE_CURRENT_BINARY_DIR}/imlui_skins/${target})
    set(label "a program that chooses no skins (${target})")
    _imlui_write_skins_source(targets ${folder}/imlui_skins.cpp "${label}" "${names}")
    _imlui_write_icons_source(icon_targets ${folder}/imlui_icons.cpp "${label}" "${packs}")
    add_library(${target} OBJECT ${folder}/imlui_skins.cpp ${folder}/imlui_icons.cpp)
    set(${out} ${targets} ${icon_targets} PARENT_SCOPE)
endfunction()
