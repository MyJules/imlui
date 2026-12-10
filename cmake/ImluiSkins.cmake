# Which skins a program links (docs/theming.md, "Designs"; docs/extending.md, "Adding a design"). Material is part of
# the library and always there. Every other skin is an add-on: a CMake target with the skin's modules and files, which
# a program links only when it chooses it, so a program that doesn't use a skin carries neither its code nor its fonts.
# imlui ships one, Fluent (imlui_skin_fluent, alias imlui::skin_fluent: src/imlui/skin/fluent/CMakeLists.txt); an app
# or a third party declares its own the same way. imlui's CMakeLists.txt includes this file, and so does the installed
# package's imluiConfig.cmake.
#
# How a program gets its skins, without imlui_core knowing any: imlui.skin.linked declares linkedSkins(), the list the
# registry registers at start, and the build generates its definition for each program, an implementation unit of
# that module that names the chosen skins' entries, linked with their targets (imlui_set_skins). A program that
# chooses none (a plain add_executable linking imlui::imlui) links imlui_skins_default instead, the same unit for every
# skin imlui ships, as an object (always linked, ahead of the libraries): imlui::imlui links it unless the program's
# IMLUI_SKINS_CHOSEN property is set (a generator expression evaluated for the program being linked). So each program
# links exactly one definition, and only the skins it lists; nothing relies on a static initializer that the linker
# would drop from a static library.
#
#   imlui_add_skin(<name> TARGET <target> MODULE <module> ENTRY <expression>)
#
#     Declares the add-on skin <name> (the name SKINS takes, lowercase letters, digits and _; by convention the design
#     name it registers): <target> is what a program that chooses it links (its modules and its files), <module> the
#     C++ module that declares its entry, and <expression> the entry, an imlui::LinkedSkin (imlui.skin.linked): its
#     name and the functions that register it (registerSkin(name, design, factory)) and give its resource packages.
#     imlui declares `fluent` (TARGET imlui_skin_fluent, MODULE imlui.skin.fluent.linked,
#     ENTRY imlui::fluent::linkedSkin); a declaration replaces an earlier one of the same name.
#
#   imlui_set_skins(<target> [<skin>...])
#
#     The add-on skins executable (or shared library) <target> links: each a name declared with imlui_add_skin, or
#     `all`, every skin declared so far (imlui's, then the app's own declared before this call). `material` is accepted
#     and changes nothing (Material is always there), so `imlui_set_skins(app material)` and `imlui_set_skins(app)` both
#     mean Material only. Generates imlui_app/<target>/imlui_skins.cpp in the current binary dir (the definition of
#     linkedSkins()), adds it to <target>, links the skins' targets, and sets <target>'s properties
#     IMLUI_SKINS_CHOSEN (ON: imlui::imlui then links no default) and IMLUI_SKINS (the names). Once per target.
#     imlui_add_app calls it (its SKINS, default IMLUI_SKINS); a program made with add_executable may call it too.
#
#   IMLUI_SKINS   cache variable: the skins imlui_add_app links when a call gives no SKINS (default `all`). It doesn't
#                 change a program that chooses none, nor imlui's tests, which always link every skin.
include_guard(GLOBAL)

set(IMLUI_SKINS "all" CACHE STRING
    "The add-on skins imlui_add_app links when a call gives no SKINS: all, names (fluent), material (Material only)")

function(imlui_add_skin name)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "TARGET;MODULE;ENTRY" "")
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
    _imlui_resolve_skins(names "${caller}" "${ARGN}")
    set(file ${CMAKE_CURRENT_BINARY_DIR}/imlui_app/${target}/imlui_skins.cpp)
    _imlui_write_skins_source(targets ${file} ${target} "${names}")
    target_sources(${target} PRIVATE ${file})
    target_link_libraries(${target} PRIVATE ${targets})
    set_target_properties(${target} PROPERTIES IMLUI_SKINS_CHOSEN ON IMLUI_SKINS "${names}"
                                               _IMLUI_SKIN_TARGETS "${targets}")
endfunction()

# Adds the object library <target> with the definition of linkedSkins() for every skin declared so far (imlui's own):
# what a program that chooses no skins links (src/CMakeLists.txt: its object, and the skins' targets), and sets <out>
# to the skins' targets.
function(_imlui_add_default_skins out target)
    _imlui_resolve_skins(names "imlui (${target})" all)
    set(file ${CMAKE_CURRENT_BINARY_DIR}/imlui_skins/${target}/imlui_skins.cpp)
    _imlui_write_skins_source(targets ${file} "a program that chooses no skins (${target})" "${names}")
    add_library(${target} OBJECT ${file})
    set(${out} ${targets} PARENT_SCOPE)
endfunction()
