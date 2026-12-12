# Which optional features a program links (docs/architecture.md, "Optional features"; docs/extending.md, "Adding a
# feature"). A feature is a part of imlui that a program uses or not (notifications today; the calendar, docking,
# tables, charts and audio next): an add-on like a skin, a CMake target with the feature's modules and files, which a
# program links only when it names it, so a program that doesn't use a feature carries neither its code nor its files.
# Unlike skins there is no required choice: a program that names no feature links the core alone. imlui finds its own
# by folder: every src/imlui/features/<name>/ with a CMakeLists.txt is one (src/CMakeLists.txt adds them and keeps them
# out of the library's own modules), whose CMakeLists.txt calls imlui_feature below. An app or a third party declares
# its own the same way. ImluiSkins.cmake includes this file, so whatever includes that (imlui's CMakeLists.txt, the
# installed package's imluiConfig.cmake) has both; the package declares imlui's features from imluiAddons.cmake.
#
# How a program gets its features, without imlui_core knowing any: imlui.features.linked declares linkedFeatures(),
# the list the core goes through (each feature's Lua functions, its Lua part, its files, its hooks). The build generates
# its definition for each program, an implementation unit of that module that names the chosen features' entries,
# linked with their targets, as linkedSkins() is (cmake/ImluiSkins.cmake). Every program that links imlui chooses its
# skins, so _imlui_set_skins writes the program's features list too (empty until imlui_set_features names some), and
# imlui_set_features writes it again when it comes after the skins: whichever comes last, the list is the program's.
#
# Where a program's skins and features meet: _imlui_link_program_addons, called when either is chosen, does what needs
# both. It writes linkedFeatures() and links the features' targets, and links a feature's look for each of the
# program's skins and the skins they build on (imlui_skin's BASE): the target declared under the global property
# _IMLUI_FEATURE_SKIN_TARGET_<feature>_<skin> (imlui_feature_look) is linked into each program that has the feature
# and the skin, or a skin built on it, and listed in its linkedLooks(); linkedSkinBases() lists its skins' BASE chains,
# which the looks registry (imlui.features.looks) falls back along.
#
#   imlui_feature(<name> [DIR <dir>] [DESCRIPTION <text>] [DEPENDS <feature>...] [NAMES <lua name>...]
#                 [TARGET <target>] [MODULE <module>] [ENTRY <expression>] [RESOURCES <manifest>] [BASE_DIR <dir>]
#                 [LINKS <target>...] [CONTROLS])
#
#     Builds and declares the feature <name> from a folder, by convention, as imlui_skin does a skin: its CMakeLists.txt
#     is one line (src/imlui/features/notifications/CMakeLists.txt: `imlui_feature(notifications)`, then its platform
#     sources); an app's own names its folder (`imlui_feature(myfeature DIR src/myfeature)`). From <dir> it makes
#     <target>_core (the modules: every *.cppm in <dir>, not in its subfolders) and <target> (the *.cpp in <dir>, e.g.
#     linked.cpp, and its files, <dir>/resources.lua), or <target> alone when it has neither. Defaults: TARGET
#     imlui_feature_<name>, MODULE imlui.features.<name>.linked and ENTRY imlui::<name>::linkedFeature (an
#     imlui::LinkedFeature, imlui.features.linked) for imlui's own features, <name>.feature and ::<name>::linkedFeature
#     for an app's. imlui's own get the alias imlui::feature_<name> and, with IMLUI_INSTALL, an installed copy.
#     DEPENDS: the features it builds on (declared before it): its modules link theirs, and a program that names it
#     links them too. A feature that imports another one's modules without declaring it fails to compile, so the rule
#     "a feature depends on the core and on what it declares" is the build's.
#     NAMES: the Lua functions and tables its part adds (`notify`, `audio`, ...), each one feature's only (another
#     feature declaring the same name is an error). Every program of the build knows them,
#     linked or not: in a program without the feature each is a stub (callable, with fields) that raises an error naming
#     the feature and its FEATURES line
#     (declaredFeatureNames(), imlui.features.linked; the unit that defines it is written once at the end of the
#     configure, the same for every program, so a feature declared after a program still counts).
#     CONTROLS: the feature has elements a skin draws, so imlui_add_feature_tests runs the skin test kit on them too.
#     DESCRIPTION: what it gives, one line (`Plot: line and bar charts`), for the developer choosing features: the
#     configure's list of the features an app could add, the "no feature" error and the editor definitions of a
#     program that doesn't link it (declaredFeatures(), imlui.features.linked). imlui's own have one each; optional.
#
#   imlui_add_feature(<name> TARGET <target> MODULE <module> ENTRY <expression> [DEPENDS <feature>...]
#                     [NAMES <lua name>...] [CONTROLS] [DESCRIPTION <text>])
#
#     The declaration imlui_feature makes once its targets exist, for a feature built some other way. <name>: what
#     FEATURES takes, lowercase letters, digits and _. A declaration replaces an earlier one of the same name.
#
#   imlui_feature_look(<feature> <skin> [SOURCE <file>] [TARGET <target>] [MODULE <module>] [ENTRY <expression>]
#                      [BASE_DIR <dir>] [LINKS <target>...])
#
#     Builds and declares the look of the feature <feature> (declared, with CONTROLS) for the skin <skin>: the module
#     <file> (default looks/<skin>.cppm in the current folder), which defines a class deriving from the feature's look
#     interface (charts: imlui::charts::ChartLook) and an imlui::LinkedLook entry {feature, skin, make}. Defaults:
#     TARGET imlui_feature_<feature>_look_<skin>; MODULE imlui.features.<feature>.looks.<skin> and ENTRY
#     imlui::<feature>::looks::<skin>::linkedLook for imlui's own, <feature>.looks.<skin> and
#     ::<feature>::looks::<skin>::linkedLook for an app's (an app skin's look for one of imlui's features:
#     `imlui_feature_look(charts brutal SOURCE src/brutal/chart_look.cppm)`). Its target links the feature's modules and
#     the skin's. A skin that isn't declared (a skin this build leaves out) is skipped.
#     A program links it when it has the feature and the skin, or a skin built on it.
#
#   imlui_add_feature_look(<feature> <skin> TARGET <target> MODULE <module> ENTRY <expression>)
#
#     The declaration imlui_feature_look makes once its target exists.
#
#   imlui_feature_permission(<feature> <name> [MANIFEST <line>...])
#
#     The runtime permission <name> (permission(), requestPermission()) is <feature>'s: its LinkedFeature describes it
#     at run time (LinkedFeature::permissions: its Android permissions, its Windows settings), MANIFEST gives the
#     Android manifest lines imlui_add_app's PERMISSIONS <name> adds (`<uses-permission .../>`). The core doesn't know
#     the name: imlui_add_app's PERMISSIONS <name> without FEATURES <feature> is a configure error, and a script of a
#     program without the feature gets an error naming it. After the feature's imlui_feature.
#
#   imlui_feature_android(<feature> [JAVA <dir>...] [CLASS <class>])
#
#     The feature's Java side: an Android app that links <feature> compiles every .java under JAVA (relative: to the
#     calling folder) into its APK, and its activity (org.imlui.ImluiActivity) makes one <class>, an
#     org.imlui.ImluiActivity.Feature that it tells of its creation and its new intents and hands to the C++ side by
#     name (ImluiActivity.feature(name)). An app that doesn't link the feature carries none of it. Called on every
#     platform (it only records); an install copies JAVA into the package (cmake/ImluiInstall.cmake).
#
#   imlui_set_features(<target> [<feature>...])
#
#     The features executable (or shared library) <target> links: names declared with imlui_add_feature, each once;
#     their DEPENDS come with them, before them. None named (or no call) is the core alone. Sets <target>'s property
#     IMLUI_FEATURES (the names, dependencies included, in the order linkedFeatures() lists them). Once per target,
#     before or after its skins are chosen. imlui_add_app, imlui_add_ui_tests and imlui_add_skin_tests call it with
#     their FEATURES (imlui_add_ui_tests' APP: the app's); a program made with add_executable calls it itself.
#     It says which features the program links in the configure's output, and the first time, which others there are
#     with their DESCRIPTION: a STATUS message for an app's program, VERBOSE for a test program and for imlui's own
#     (`cmake --log-level=VERBOSE` shows them). A name that isn't declared is an error listing those that are, with a
#     "did you mean" for a near one.
#
#   imlui_set_own_names(<target> <lua name>...)
#
#     The Lua names program <target> makes its own in C++ (its singletons, element types and globals: `audio` in an app
#     with its own audio object) that are also a feature's NAMES: the build's check of its scripts (below) doesn't take
#     a use of one for the feature's. A name of a feature <target> links is an error (at the end of its directory): the
#     feature's would hide or replace the app's (registerSingleton and registerType refuse it at run time too). Sets
#     <target>'s property IMLUI_OWN_NAMES. imlui_add_app calls it with its OWN_NAMES.
#
#   The check of an app's scripts: for each resource manifest a program adds (imlui_add_resources) outside imlui's own
#   build, a build step (imlui_rc --check-features, re-run when a script changes) reads its Lua scripts for the NAMES of
#   the features the program doesn't link, and warns at each one's first use in a script, with its line:
#
#       main.lua:40: warning: DatePicker is the calendar feature's, which my_app doesn't link: add calendar to its
#       FEATURES (imlui_add_app(my_app ... FEATURES calendar))
#
#   A name in a comment or a string isn't a use, nor one the script makes its own (`local audio`, a parameter,
#   `audio = ...`), nor another table's field (`settings.audio`; `ui.DatePicker` is a use). With the option
#   IMLUI_FEATURES_STRICT ON, or the program's property IMLUI_FEATURES_STRICT ON (which wins either way), a use is an
#   error that fails the build.
#
#   imlui_set_audio_formats(<target> <format>...)
#
#     The audio formats a program that links the `audio` feature decodes: wav, ogg (Vorbis), mp3, flac, each once. Without
#     it, all four. The program's generated unit (imlui_audio_formats.cpp, next to imlui_features.cpp) defines
#     linkedFormats() (imlui.features.audio.formats) from them, so the linker drops the other formats' decoders; a file
#     of one of those is an error that names AUDIO_FORMATS. Sets <target>'s property IMLUI_AUDIO_FORMATS, before or after
#     its features are chosen. imlui_add_app calls it with its AUDIO_FORMATS, and imlui_add_ui_tests' APP takes the app's.
include_guard(GLOBAL)

option(IMLUI_FEATURES_STRICT "A use of a feature the program doesn't link, in an app's scripts, fails the build" OFF)

function(imlui_add_feature name)
    cmake_parse_arguments(PARSE_ARGV 1 arg "CONTROLS" "TARGET;MODULE;ENTRY;DESCRIPTION" "DEPENDS;NAMES")
    set(caller "imlui_add_feature(${name})")
    if(arg_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "${caller}: unknown arguments ${arg_UNPARSED_ARGUMENTS}")
    endif()
    if(NOT name MATCHES "^[a-z][a-z0-9_]*$" OR name STREQUAL "all" OR name STREQUAL "none")
        message(FATAL_ERROR "${caller}: the name must be lowercase letters, digits and _, and not `all` nor `none`")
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
    get_property(declared GLOBAL PROPERTY IMLUI_FEATURES_DECLARED)
    foreach(dependency IN LISTS arg_DEPENDS)
        if(NOT dependency IN_LIST declared)
            list(JOIN declared ", " known)
            message(FATAL_ERROR "${caller}: DEPENDS ${dependency}, which isn't declared (yet): declare a feature's "
                                "dependencies before it (declared: ${known})")
        endif()
    endforeach()
    list(APPEND declared ${name})
    list(REMOVE_DUPLICATES declared)
    set_property(GLOBAL PROPERTY IMLUI_FEATURES_DECLARED ${declared})
    set_property(GLOBAL PROPERTY _IMLUI_FEATURE_TARGET_${name} ${arg_TARGET})
    set_property(GLOBAL PROPERTY _IMLUI_FEATURE_MODULE_${name} ${arg_MODULE})
    set_property(GLOBAL PROPERTY _IMLUI_FEATURE_ENTRY_${name} "${arg_ENTRY}")
    set_property(GLOBAL PROPERTY _IMLUI_FEATURE_DEPENDS_${name} "${arg_DEPENDS}")
    set_property(GLOBAL PROPERTY _IMLUI_FEATURE_CONTROLS_${name} ${arg_CONTROLS})
    foreach(lua_name IN LISTS arg_NAMES)
        if(NOT lua_name MATCHES "^[A-Za-z_][A-Za-z0-9_]*$")
            message(FATAL_ERROR "${caller}: NAMES '${lua_name}' isn't a Lua name")
        endif()
        # One feature's: a script's use, the "isn't linked" error and the build's check name the one feature.
        get_property(owner GLOBAL PROPERTY _IMLUI_FEATURE_OF_NAME_${lua_name})
        if(owner AND NOT owner STREQUAL name)
            message(FATAL_ERROR "${caller}: NAMES ${lua_name} is the ${owner} feature's already: give it another name")
        endif()
        set_property(GLOBAL PROPERTY _IMLUI_FEATURE_OF_NAME_${lua_name} ${name})
    endforeach()
    set_property(GLOBAL PROPERTY _IMLUI_FEATURE_NAMES_${name} "${arg_NAMES}")
    string(REGEX REPLACE "[ \t\r\n]+" " " description "${arg_DESCRIPTION}")
    string(STRIP "${description}" description)
    set_property(GLOBAL PROPERTY _IMLUI_FEATURE_DESCRIPTION_${name} "${description}")
endfunction()

function(imlui_feature name)
    # imlui's own features: imlui.features.<name>.linked, imlui::<name>::linkedFeature; an app's: <name>.feature,
    # ::<name>::linkedFeature (from the global namespace, as imlui_skin's).
    _imlui_addon_is_own(own)
    if(own)
        set(module imlui.features.${name}.linked)
        set(entry imlui::${name}::linkedFeature)
    else()
        set(module ${name}.feature)
        set(entry ::${name}::linkedFeature)
    endif()
    # The add-on's own keywords are listed here too, so DEPENDS and NAMES end at them (NAMES a LINKS b: b is a link).
    set(addon_one DIR TARGET MODULE ENTRY RESOURCES BASE_DIR)
    cmake_parse_arguments(feature "CONTROLS" "${addon_one};DESCRIPTION" "DEPENDS;NAMES;LINKS" ${ARGN})
    set(addon_args ${feature_UNPARSED_ARGUMENTS})
    foreach(keyword IN LISTS addon_one ITEMS LINKS)
        if(DEFINED feature_${keyword})
            list(APPEND addon_args ${keyword} ${feature_${keyword}})
        endif()
    endforeach()
    _imlui_parse_addon(feature ${name} imlui_feature_${name} ${module} ${entry} "" ${addon_args})
    # The features it builds on: their modules, for its own to import.
    set(links ${arg_LINKS})
    foreach(dependency IN LISTS feature_DEPENDS)
        get_property(target GLOBAL PROPERTY _IMLUI_FEATURE_TARGET_${dependency})
        if(target)
            list(APPEND links ${target})
        endif()
    endforeach()
    _imlui_add_addon_targets(feature ${name} ${arg_DIR} ${arg_TARGET} ${arg_BASE_DIR} "${arg_RESOURCES}" "${links}")
    set(controls "")
    if(feature_CONTROLS)
        set(controls CONTROLS)
    endif()
    imlui_add_feature(${name} TARGET ${arg_TARGET} MODULE ${arg_MODULE} ENTRY ${arg_ENTRY}
                      DEPENDS ${feature_DEPENDS} NAMES ${feature_NAMES} ${controls}
                      DESCRIPTION "${feature_DESCRIPTION}")
endfunction()

function(imlui_add_feature_look feature skin)
    cmake_parse_arguments(PARSE_ARGV 2 arg "" "TARGET;MODULE;ENTRY" "")
    set(caller "imlui_add_feature_look(${feature} ${skin})")
    if(arg_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "${caller}: unknown arguments ${arg_UNPARSED_ARGUMENTS}")
    endif()
    foreach(key TARGET MODULE ENTRY)
        if(NOT arg_${key})
            message(FATAL_ERROR "${caller}: ${key} is required")
        endif()
    endforeach()
    if(NOT TARGET ${arg_TARGET})
        message(FATAL_ERROR "${caller}: ${arg_TARGET} isn't a target")
    endif()
    get_property(declared GLOBAL PROPERTY IMLUI_FEATURES_DECLARED)
    if(NOT feature IN_LIST declared)
        message(FATAL_ERROR "${caller}: no feature '${feature}' declared (yet)")
    endif()
    get_property(controls GLOBAL PROPERTY _IMLUI_FEATURE_CONTROLS_${feature})
    if(NOT controls)
        message(FATAL_ERROR "${caller}: ${feature} has no CONTROLS, so no look to give")
    endif()
    set_property(GLOBAL PROPERTY _IMLUI_FEATURE_SKIN_TARGET_${feature}_${skin} ${arg_TARGET})
    set_property(GLOBAL PROPERTY _IMLUI_FEATURE_LOOK_MODULE_${feature}_${skin} ${arg_MODULE})
    set_property(GLOBAL PROPERTY _IMLUI_FEATURE_LOOK_ENTRY_${feature}_${skin} "${arg_ENTRY}")
    set_property(GLOBAL APPEND PROPERTY _IMLUI_FEATURE_LOOKS_${feature} ${skin})
    get_property(looks GLOBAL PROPERTY _IMLUI_FEATURE_LOOKS_${feature})
    list(REMOVE_DUPLICATES looks)
    set_property(GLOBAL PROPERTY _IMLUI_FEATURE_LOOKS_${feature} ${looks})
endfunction()

function(imlui_feature_look feature skin)
    set(caller "imlui_feature_look(${feature} ${skin})")
    cmake_parse_arguments(PARSE_ARGV 2 arg "" "SOURCE;TARGET;MODULE;ENTRY;BASE_DIR" "LINKS")
    if(arg_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "${caller}: unknown arguments ${arg_UNPARSED_ARGUMENTS}")
    endif()
    get_property(skins GLOBAL PROPERTY IMLUI_SKINS_DECLARED)
    if(NOT skin IN_LIST skins)
        return() # a skin this build leaves out: no program can choose it
    endif()
    get_property(feature_target GLOBAL PROPERTY _IMLUI_FEATURE_TARGET_${feature})
    if(NOT feature_target)
        message(FATAL_ERROR "${caller}: no feature '${feature}' declared (yet)")
    endif()
    _imlui_addon_is_own(own)
    if(NOT arg_SOURCE)
        set(arg_SOURCE looks/${skin}.cppm)
    endif()
    cmake_path(ABSOLUTE_PATH arg_SOURCE BASE_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} NORMALIZE)
    if(NOT EXISTS ${arg_SOURCE})
        message(FATAL_ERROR "${caller}: no ${arg_SOURCE}")
    endif()
    if(NOT arg_TARGET)
        set(arg_TARGET imlui_feature_${feature}_look_${skin})
    endif()
    if(NOT arg_MODULE)
        if(own)
            set(arg_MODULE imlui.features.${feature}.looks.${skin})
        else()
            set(arg_MODULE ${feature}.looks.${skin})
        endif()
    endif()
    if(NOT arg_ENTRY)
        if(own)
            set(arg_ENTRY imlui::${feature}::looks::${skin}::linkedLook)
        else()
            set(arg_ENTRY ::${feature}::looks::${skin}::linkedLook)
        endif()
    endif()
    if(NOT arg_BASE_DIR)
        if(own)
            set(arg_BASE_DIR ${_IMLUI_LIBRARY_SOURCE_DIR})
        else()
            cmake_path(GET arg_SOURCE PARENT_PATH arg_BASE_DIR)
        endif()
    endif()
    # The modules it builds on: the feature's and the skin's (their _core targets when they have one: what an
    # installed package exports).
    set(links ${arg_LINKS})
    get_property(skin_target GLOBAL PROPERTY _IMLUI_SKIN_TARGET_${skin})
    foreach(t IN ITEMS ${feature_target} ${skin_target})
        get_target_property(aliased ${t} ALIASED_TARGET)
        if(aliased)
            set(t ${aliased})
        endif()
        if(TARGET ${t}_core)
            list(APPEND links ${t}_core)
        else()
            list(APPEND links ${t})
        endif()
    endforeach()
    add_library(${arg_TARGET} STATIC)
    target_sources(${arg_TARGET} PUBLIC FILE_SET CXX_MODULES BASE_DIRS ${arg_BASE_DIR} FILES ${arg_SOURCE})
    target_link_libraries(${arg_TARGET} PUBLIC ${links})
    if(TARGET ext::imgui)
        target_link_libraries(${arg_TARGET} PRIVATE ext::imgui)
    endif()
    target_compile_features(${arg_TARGET} PUBLIC cxx_std_23)
    imlui_set_warnings(${arg_TARGET})
    imlui_set_hardening(${arg_TARGET})
    if(NOT (own AND IMLUI_INSTALL))
        set_target_properties(${arg_TARGET} PROPERTIES EXCLUDE_FROM_ALL ON)
    endif()
    if(own)
        set(export feature_${feature}_look_${skin})
        add_library(imlui::${export} ALIAS ${arg_TARGET})
        set_property(GLOBAL PROPERTY _IMLUI_ADDON_EXPORT_look_${feature}_${skin} imlui::${export})
        if(IMLUI_INSTALL)
            set_target_properties(${arg_TARGET} PROPERTIES EXPORT_NAME ${export})
            install(TARGETS ${arg_TARGET} EXPORT imluiTargets
                ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
                FILE_SET CXX_MODULES DESTINATION ${IMLUI_INSTALL_MODULEDIR}
            )
        endif()
    endif()
    imlui_add_feature_look(${feature} ${skin} TARGET ${arg_TARGET} MODULE ${arg_MODULE} ENTRY ${arg_ENTRY})
endfunction()

# The declared features <names> with their dependencies (each once, a dependency before what depends on it), in <out>.
function(_imlui_resolve_features out caller names)
    get_property(declared GLOBAL PROPERTY IMLUI_FEATURES_DECLARED)
    set(resolved "")
    # Depth first: a feature's dependencies go in before it.
    foreach(name IN LISTS names)
        if(name STREQUAL "")
            continue()
        endif()
        if(NOT name IN_LIST declared)
            _imlui_closest_feature(closest ${name})
            set(hint "")
            if(closest)
                set(hint " Did you mean '${closest}'?")
            endif()
            _imlui_feature_list(known "${declared}")
            if(NOT known)
                set(known "\n  none")
            endif()
            message(FATAL_ERROR "${caller}: no feature '${name}'.${hint} The features this build has "
                                "(docs/features.md):${known}")
        endif()
        _imlui_feature_with_depends(resolved ${name} "${resolved}")
    endforeach()
    set(${out} ${resolved} PARENT_SCOPE)
endfunction()

# <out>: the features <names>, one per line ("\n  <name>  <description>"), in a message's text.
function(_imlui_feature_list out names)
    set(width 0)
    foreach(name IN LISTS names)
        string(LENGTH "${name}" length)
        if(length GREATER width)
            set(width ${length})
        endif()
    endforeach()
    set(text "")
    foreach(name IN LISTS names)
        get_property(description GLOBAL PROPERTY _IMLUI_FEATURE_DESCRIPTION_${name})
        string(LENGTH "${name}" length)
        math(EXPR pad "${width} - ${length} + 2")
        string(REPEAT " " ${pad} spaces)
        if(description)
            string(APPEND text "\n  ${name}${spaces}${description}")
        else()
            string(APPEND text "\n  ${name}")
        endif()
    endforeach()
    set(${out} "${text}" PARENT_SCOPE)
endfunction()

# Tells which features program <target> links (<names>) and, the first time in a configure, what else there is: a
# STATUS message for an app's program; VERBOSE for imlui's own (its project's: its tests and tools) and for test
# programs (_IMLUI_FEATURES_QUIET, set by the functions that make them), so an app's configure shows its own programs.
function(_imlui_report_features target names)
    set(level STATUS)
    if(_IMLUI_FEATURES_QUIET OR PROJECT_NAME STREQUAL "imlui") # imlui's own programs: its tests, its tools
        set(level VERBOSE)
    endif()
    list(JOIN names " " linked)
    if(NOT linked)
        set(linked "none (the core alone)")
    endif()
    get_property(declared GLOBAL PROPERTY IMLUI_FEATURES_DECLARED)
    set(others ${declared})
    if(names)
        list(REMOVE_ITEM others ${names})
    endif()
    get_property(listed GLOBAL PROPERTY _IMLUI_FEATURES_LISTED_${level})
    if(others AND NOT listed)
        set_property(GLOBAL PROPERTY _IMLUI_FEATURES_LISTED_${level} ON)
        _imlui_feature_list(list "${others}")
        message(${level} "imlui: ${target} links the features: ${linked}. Also available (FEATURES <name>, "
                         "docs/features.md):${list}")
    else()
        message(${level} "imlui: ${target} links the features: ${linked}")
    endif()
endfunction()

# <out>: the declared feature <name> is likely a typo of (one name contains the other, or an edit distance of at most
# a third of the name), or empty.
function(_imlui_closest_feature out name)
    get_property(declared GLOBAL PROPERTY IMLUI_FEATURES_DECLARED)
    string(LENGTH "${name}" name_length)
    math(EXPR limit "(${name_length} + 2) / 3")
    set(best "")
    set(best_distance 1000)
    foreach(candidate IN LISTS declared)
        string(FIND "${candidate}" "${name}" inside)
        string(FIND "${name}" "${candidate}" around)
        if(name_length GREATER 2 AND (inside GREATER -1 OR around GREATER -1))
            set(distance 0)
        else()
            _imlui_edit_distance(distance "${name}" "${candidate}")
        endif()
        if(distance LESS best_distance)
            set(best ${candidate})
            set(best_distance ${distance})
        endif()
    endforeach()
    if(best_distance GREATER limit)
        set(best "")
    endif()
    set(${out} "${best}" PARENT_SCOPE)
endfunction()

# <out>: the edit (Levenshtein) distance between <a> and <b>, a row at a time.
function(_imlui_edit_distance out a b)
    string(LENGTH "${a}" la)
    string(LENGTH "${b}" lb)
    if(la EQUAL 0 OR lb EQUAL 0)
        math(EXPR distance "${la} + ${lb}")
        set(${out} ${distance} PARENT_SCOPE)
        return()
    endif()
    set(row "")
    foreach(j RANGE 0 ${lb})
        list(APPEND row ${j})
    endforeach()
    math(EXPR la_last "${la} - 1")
    math(EXPR lb_last "${lb} - 1")
    foreach(i RANGE 0 ${la_last})
        string(SUBSTRING "${a}" ${i} 1 ca)
        math(EXPR next "${i} + 1")
        foreach(j RANGE 0 ${lb_last})
            string(SUBSTRING "${b}" ${j} 1 cb)
            math(EXPR j1 "${j} + 1")
            list(GET row ${j} diagonal)
            list(GET row ${j1} up)
            list(GET next ${j} left)
            if(ca STREQUAL cb)
                set(cost ${diagonal})
            else()
                math(EXPR cost "${diagonal} + 1")
            endif()
            math(EXPR up "${up} + 1")
            math(EXPR left "${left} + 1")
            if(up LESS cost)
                set(cost ${up})
            endif()
            if(left LESS cost)
                set(cost ${left})
            endif()
            list(APPEND next ${cost})
        endforeach()
        set(row ${next})
    endforeach()
    list(GET row ${lb} distance)
    set(${out} ${distance} PARENT_SCOPE)
endfunction()

# <list> with <name> appended after its dependencies (which are declared before it, so there is no cycle), in <out>.
function(_imlui_feature_with_depends out name list)
    if(name IN_LIST list)
        set(${out} ${list} PARENT_SCOPE)
        return()
    endif()
    get_property(depends GLOBAL PROPERTY _IMLUI_FEATURE_DEPENDS_${name})
    foreach(dependency IN LISTS depends)
        _imlui_feature_with_depends(list ${dependency} "${list}")
    endforeach()
    list(APPEND list ${name})
    set(${out} ${list} PARENT_SCOPE)
endfunction()

function(imlui_set_features target)
    set(caller "imlui_set_features(${target})")
    if(NOT TARGET ${target})
        message(FATAL_ERROR "${caller}: no such target")
    endif()
    get_target_property(type ${target} TYPE)
    if(NOT type MATCHES "^(EXECUTABLE|SHARED_LIBRARY|MODULE_LIBRARY)$")
        message(FATAL_ERROR "${caller}: only a program (an executable, a shared library) chooses features, not a "
                            "${type}: the choice is made where the program is linked")
    endif()
    get_target_property(chosen ${target} IMLUI_FEATURES_CHOSEN)
    if(chosen)
        message(FATAL_ERROR "${caller}: its features are already chosen (imlui_add_app's FEATURES, "
                            "imlui_add_ui_tests, or an earlier imlui_set_features)")
    endif()
    _imlui_resolve_features(names "${caller}" "${ARGN}")
    set_target_properties(${target} PROPERTIES IMLUI_FEATURES_CHOSEN ON IMLUI_FEATURES "${names}")
    _imlui_report_features(${target} "${names}")
    _imlui_link_program_addons(${target})
    # The UI test programs that take this program's choice (imlui_add_ui_tests' APP) and took its skins before it named
    # its features.
    get_property(followers GLOBAL PROPERTY _IMLUI_FEATURE_FOLLOWERS_${target})
    set_property(GLOBAL PROPERTY _IMLUI_FEATURE_FOLLOWERS_${target} "")
    set(_IMLUI_FEATURES_QUIET ON) # its UI tests: the app's choice, reported already
    foreach(follower IN LISTS followers)
        _imlui_take_audio_formats(${follower} ${target})
        imlui_set_features(${follower} ${names})
    endforeach()
endfunction()

# ---------------------------------------------------------------------------------------------- an app's own names

function(imlui_set_own_names target)
    if(NOT TARGET ${target})
        message(FATAL_ERROR "imlui_set_own_names(${target}): no such target")
    endif()
    foreach(name IN LISTS ARGN)
        if(NOT name MATCHES "^[A-Za-z_][A-Za-z0-9_]*$")
            message(FATAL_ERROR "imlui_set_own_names(${target}): '${name}' isn't a Lua name")
        endif()
    endforeach()
    set_property(TARGET ${target} APPEND PROPERTY IMLUI_OWN_NAMES ${ARGN})
    # Checked against its features once they are final.
    get_property(deferred TARGET ${target} PROPERTY _IMLUI_OWN_NAMES_DEFERRED)
    if(NOT deferred)
        set_property(TARGET ${target} PROPERTY _IMLUI_OWN_NAMES_DEFERRED ON)
        cmake_language(EVAL CODE "cmake_language(DEFER CALL _imlui_check_own_names [[${target}]])")
    endif()
endfunction()

# The end of <target>'s directory: none of its OWN_NAMES may be a name of a feature it links.
function(_imlui_check_own_names target)
    get_target_property(features ${target} IMLUI_FEATURES)
    get_target_property(own ${target} IMLUI_OWN_NAMES)
    foreach(name IN LISTS own)
        get_property(feature GLOBAL PROPERTY _IMLUI_FEATURE_OF_NAME_${name})
        if(feature AND feature IN_LIST features)
            message(FATAL_ERROR "${target}: OWN_NAMES ${name} is the ${feature} feature's, which ${target} links: "
                                "give yours another name, or leave ${feature} out of its FEATURES")
        endif()
    endforeach()
endfunction()

# -------------------------------------------------------------------------------------- the check of an app's scripts

# imlui_add_resources' call for each manifest <manifest> it adds to <target> (its generated files in <dir>, under
# <name>), at the end of <target>'s directory: for a program of an app (not imlui's own build: its tests' scripts use
# every feature), adds the build step that reads the manifest's scripts for the names of the features <target> doesn't
# link (imlui_rc --check-features), as a source of <target>. Once per manifest and set of names: a program's UI tests,
# which add its manifest again, don't print its warnings twice.
function(_imlui_feature_check target manifest name dir)
    get_target_property(type ${target} TYPE)
    get_target_property(folder ${target} _IMLUI_APP_FOLDER)
    if(NOT type MATCHES "^(EXECUTABLE|SHARED_LIBRARY|MODULE_LIBRARY)$" OR NOT folder)
        return()
    endif()
    get_target_property(features ${target} IMLUI_FEATURES)
    get_target_property(own ${target} IMLUI_OWN_NAMES)
    get_target_property(app ${target} _IMLUI_FEATURES_APP)
    if(app)
        get_target_property(app_own ${app} IMLUI_OWN_NAMES)
        list(APPEND own ${app_own})
    endif()
    get_property(declared GLOBAL PROPERTY IMLUI_FEATURES_DECLARED)
    set(text "")
    foreach(feature IN LISTS declared)
        if(feature IN_LIST features)
            continue()
        endif()
        get_property(names GLOBAL PROPERTY _IMLUI_FEATURE_NAMES_${feature})
        foreach(lua_name IN LISTS names)
            if(NOT lua_name IN_LIST own)
                string(APPEND text "${lua_name} ${feature}\n")
            endif()
        endforeach()
    endforeach()
    if(NOT text)
        return()
    endif()
    string(MD5 key "${manifest}\n${text}")
    get_property(done GLOBAL PROPERTY _IMLUI_FEATURE_CHECKED_${key})
    if(done)
        return()
    endif()
    set_property(GLOBAL PROPERTY _IMLUI_FEATURE_CHECKED_${key} ON)
    set(names_file ${dir}/${name}.features)
    set(stamp ${dir}/${name}.features.stamp)
    file(CONFIGURE OUTPUT ${names_file} CONTENT "program ${target}\n${text}")
    set(strict ${IMLUI_FEATURES_STRICT})
    get_target_property(own_strict ${target} IMLUI_FEATURES_STRICT)
    if(NOT own_strict STREQUAL "own_strict-NOTFOUND")
        set(strict ${own_strict})
    endif()
    set(flags "")
    if(strict)
        set(flags --strict)
    endif()
    add_custom_command(
        OUTPUT ${stamp}
        COMMAND imlui::imlui_rc --check-features ${flags} ${manifest} ${names_file} ${stamp}
        DEPENDS imlui::imlui_rc ${manifest} ${names_file}
        DEPFILE ${stamp}.d
        COMMENT "Checking the scripts of ${manifest} for features ${target} doesn't link"
        VERBATIM
    )
    target_sources(${target} PRIVATE ${stamp})
endfunction()

# ---------------------------------------------------------------------------------------------------- audio formats

function(imlui_set_audio_formats target)
    set(caller "imlui_set_audio_formats(${target})")
    if(NOT TARGET ${target})
        message(FATAL_ERROR "${caller}: no such target")
    endif()
    _imlui_check_audio_formats("${caller}" "${ARGN}")
    set_target_properties(${target} PROPERTIES IMLUI_AUDIO_FORMATS "${ARGN}")
    _imlui_link_program_addons(${target}) # written again when the program links audio already
endfunction()

# Fails unless <formats> are known audio formats, at least one, each once.
function(_imlui_check_audio_formats caller formats)
    if(NOT formats)
        message(FATAL_ERROR "${caller}: no audio format named (wav, ogg, mp3, flac)")
    endif()
    set(seen "")
    set(known wav ogg mp3 flac)
    foreach(format IN LISTS formats)
        if(NOT format IN_LIST known)
            message(FATAL_ERROR "${caller}: no audio format '${format}' (wav, ogg, mp3, flac)")
        endif()
        if(format IN_LIST seen)
            message(FATAL_ERROR "${caller}: audio format '${format}' named twice")
        endif()
        list(APPEND seen ${format})
    endforeach()
endfunction()

# <target> (a UI test program) decodes what <app> does.
function(_imlui_take_audio_formats target app)
    get_target_property(formats ${app} IMLUI_AUDIO_FORMATS)
    if(formats)
        set_target_properties(${target} PROPERTIES IMLUI_AUDIO_FORMATS "${formats}")
    endif()
endfunction()

# For a program that links `audio`: writes <folder>/imlui_audio_formats.cpp, the definition of linkedFormats() from its
# IMLUI_AUDIO_FORMATS (all four without it), and adds it to the program once.
function(_imlui_link_audio_formats target folder)
    get_target_property(formats ${target} IMLUI_AUDIO_FORMATS)
    if(NOT formats)
        set(formats wav ogg mp3 flac)
    endif()
    set(decoders "")
    foreach(format IN LISTS formats)
        if(format STREQUAL "ogg")
            set(format vorbis)
        endif()
        list(APPEND decoders "${format}Decoder()")
    endforeach()
    list(LENGTH decoders count)
    list(JOIN decoders ", " decoders)
    list(JOIN formats ", " listed)
    set(file ${folder}/imlui_audio_formats.cpp)
    file(CONFIGURE OUTPUT ${file} CONTENT [=[
// Generated by cmake/ImluiFeatures.cmake for @target@: the audio formats it decodes, @listed@. Do not edit.
module imlui.features.audio.formats;

import std;

namespace imlui::audio {

std::span<const FormatDecoder> linkedFormats() {
    static const std::array<FormatDecoder, @count@> formats{@decoders@};
    return formats;
}

} // namespace imlui::audio
]=] @ONLY)
    get_target_property(added ${target} _IMLUI_AUDIO_FORMATS_SOURCE)
    if(NOT added)
        target_sources(${target} PRIVATE ${file})
        set_target_properties(${target} PROPERTIES _IMLUI_AUDIO_FORMATS_SOURCE ON)
    endif()
endfunction()

# UI test program <target> takes <app>'s features (imlui_add_ui_tests' APP, as it takes its skins: _imlui_take_app_skins
# calls this): now when <app> has named them, else when it does (imlui_set_features). An app that never names any links
# the core alone, and so do its UI tests. Its audio formats too.
function(_imlui_features_from_app target app)
    get_target_property(aliased ${app} ALIASED_TARGET)
    if(aliased)
        set(app ${aliased})
    endif()
    set_target_properties(${target} PROPERTIES _IMLUI_FEATURES_APP ${app}) # its OWN_NAMES are the UI tests' too
    get_target_property(chosen ${app} IMLUI_FEATURES_CHOSEN)
    if(chosen)
        get_target_property(names ${app} IMLUI_FEATURES)
        if(NOT names)
            set(names "")
        endif()
        set(_IMLUI_FEATURES_QUIET ON) # the app's choice, reported already
        _imlui_take_audio_formats(${target} ${app})
        imlui_set_features(${target} ${names})
    else()
        set_property(GLOBAL APPEND PROPERTY _IMLUI_FEATURE_FOLLOWERS_${app} ${target})
    endif()
endfunction()

# Where a program's skins and features meet: once its skins are chosen (_imlui_set_skins, which calls this), writes
# its definition of linkedFeatures() (imlui_app/<target>/imlui_features.cpp next to its skins' list) from IMLUI_FEATURES
# (none yet: empty), adds it, and links the features' targets and the targets a feature declares for one of the
# program's skins. imlui_set_features calls it again when it comes after the skins: the file is written again and what
# wasn't linked yet is linked. Before the skins are chosen it does nothing: their choice calls it.
function(_imlui_link_program_addons target)
    get_target_property(folder ${target} _IMLUI_APP_FOLDER)
    if(NOT folder)
        return()
    endif()
    get_target_property(features ${target} IMLUI_FEATURES)
    if(NOT features)
        set(features "")
    endif()
    get_target_property(skins ${target} IMLUI_SKINS)
    if(NOT skins OR skins STREQUAL "none")
        set(skins "")
    endif()
    # The skins and the skins they build on (BASE), each once, and each one's base.
    set(chains "")
    set(bases "")
    foreach(skin IN LISTS skins)
        _imlui_skin_chain(chain ${skin})
        foreach(link IN LISTS chain)
            if(link IN_LIST chains)
                continue()
            endif()
            list(APPEND chains ${link})
            get_property(base GLOBAL PROPERTY _IMLUI_SKIN_BASE_${link})
            if(base)
                list(APPEND bases "${link}=${base}")
            endif()
        endforeach()
    endforeach()
    # A feature's look for one of those skins: linked when the program has both.
    set(looks "")
    foreach(feature IN LISTS features)
        foreach(skin IN LISTS chains)
            get_property(pair GLOBAL PROPERTY _IMLUI_FEATURE_SKIN_TARGET_${feature}_${skin})
            if(pair)
                list(APPEND looks "${feature}=${skin}")
            endif()
        endforeach()
    endforeach()
    _imlui_write_features_source(targets ${folder}/imlui_features.cpp ${target} "${features}" "${looks}" "${bases}")
    get_target_property(linked ${target} _IMLUI_FEATURE_TARGETS)
    if(NOT linked)
        set(linked "")
        _imlui_feature_names_source(names_source)
        target_sources(${target} PRIVATE ${folder}/imlui_features.cpp ${names_source})
    endif()
    set(new ${targets})
    if(linked)
        list(REMOVE_ITEM new ${linked})
    endif()
    if(new)
        target_link_libraries(${target} PRIVATE ${new})
    endif()
    list(APPEND linked ${new})
    # The audio formats it decodes (imlui_set_audio_formats), when it links audio; naming them without it is an error.
    get_target_property(audio_formats ${target} IMLUI_AUDIO_FORMATS)
    get_target_property(features_chosen ${target} IMLUI_FEATURES_CHOSEN)
    if("audio" IN_LIST features)
        _imlui_link_audio_formats(${target} ${folder})
    elseif(audio_formats AND features_chosen)
        message(FATAL_ERROR "${target}: AUDIO_FORMATS ${audio_formats} without the audio feature: add audio to its "
                            "FEATURES")
    endif()
    # Never empty once the file is added: the property also says it was.
    if(NOT linked)
        set(linked "-")
    endif()
    set_target_properties(${target} PROPERTIES _IMLUI_FEATURE_TARGETS "${linked}")
endfunction()

# Writes <file>, the definitions of linkedFeatures() for the declared features <names>, linkedLooks() for <looks>
# (feature=skin pairs) and linkedSkinBases() for <bases> (skin=base pairs), and sets <out> to their targets.
# file(CONFIGURE) writes only when the text changed, so a re-configure doesn't rebuild the program.
function(_imlui_write_features_source out file label names looks bases)
    set(imports "")
    set(entries "")
    set(targets "")
    foreach(name IN LISTS names)
        get_property(target GLOBAL PROPERTY _IMLUI_FEATURE_TARGET_${name})
        get_property(module GLOBAL PROPERTY _IMLUI_FEATURE_MODULE_${name})
        get_property(entry GLOBAL PROPERTY _IMLUI_FEATURE_ENTRY_${name})
        string(APPEND imports "import ${module};\n")
        list(APPEND entries "${entry}")
        list(APPEND targets ${target})
    endforeach()
    set(look_entries "")
    foreach(pair IN LISTS looks)
        string(REPLACE "=" ";" pair ${pair})
        list(GET pair 0 feature)
        list(GET pair 1 skin)
        get_property(target GLOBAL PROPERTY _IMLUI_FEATURE_SKIN_TARGET_${feature}_${skin})
        get_property(module GLOBAL PROPERTY _IMLUI_FEATURE_LOOK_MODULE_${feature}_${skin})
        get_property(entry GLOBAL PROPERTY _IMLUI_FEATURE_LOOK_ENTRY_${feature}_${skin})
        string(APPEND imports "import ${module};\n")
        list(APPEND look_entries "${entry}")
        list(APPEND targets ${target})
    endforeach()
    set(base_entries "")
    foreach(pair IN LISTS bases)
        string(REPLACE "=" ";" pair ${pair})
        list(GET pair 0 skin)
        list(GET pair 1 base)
        list(APPEND base_entries "LinkedSkinBase{\"${skin}\", \"${base}\"}")
    endforeach()
    list(LENGTH look_entries look_count)
    list(LENGTH base_entries base_count)
    list(JOIN look_entries ", " look_entries)
    list(JOIN base_entries ", " base_entries)
    list(LENGTH names count)
    list(JOIN entries ", " entries)
    list(JOIN names ", " listed)
    if(NOT names)
        set(listed "none (the core alone)")
    endif()
    # As _imlui_write_skins_source: an implementation unit of imlui.features.linked, compiled into the program.
    file(CONFIGURE OUTPUT ${file} CONTENT [=[
// Generated by cmake/ImluiFeatures.cmake for @label@: the features it links, @listed@. Do not edit.
module imlui.features.linked;

import std;

@imports@
namespace imlui {

std::span<const LinkedFeature> linkedFeatures() {
    static const std::array<LinkedFeature, @count@> features{@entries@};
    return features;
}

std::span<const LinkedLook> linkedLooks() {
    static const std::array<LinkedLook, @look_count@> looks{@look_entries@};
    return looks;
}

std::span<const LinkedSkinBase> linkedSkinBases() {
    static const std::array<LinkedSkinBase, @base_count@> bases{@base_entries@};
    return bases;
}

} // namespace imlui
]=] @ONLY)
    set(${out} ${targets} PARENT_SCOPE)
endfunction()

# The unit that defines declaredFeatureNames() (imlui.features.linked) for every program of the build, in <out>: one
# file in the top build folder, written at the end of the top directory's configure (cmake_language(DEFER)), when
# every feature has been declared, from their NAMES and their permissions (imlui_feature_permission,
# cmake/ImluiAndroid.cmake).
function(_imlui_feature_names_source out)
    set(file ${CMAKE_BINARY_DIR}/imlui_app/imlui_feature_names.cpp)
    get_property(deferred GLOBAL PROPERTY _IMLUI_FEATURE_NAMES_DEFERRED)
    if(NOT deferred)
        set_property(GLOBAL PROPERTY _IMLUI_FEATURE_NAMES_DEFERRED ON)
        # The values now: a deferred call's arguments are evaluated when it runs, where this function's are gone.
        cmake_language(EVAL CODE "cmake_language(DEFER DIRECTORY [[${CMAKE_SOURCE_DIR}]] CALL \
                                   _imlui_write_feature_names_source [[${file}]])")
    endif()
    set(${out} ${file} PARENT_SCOPE)
endfunction()

function(_imlui_write_feature_names_source file)
    get_property(declared GLOBAL PROPERTY IMLUI_FEATURES_DECLARED)
    set(entries "")
    set(features "")
    foreach(feature IN LISTS declared)
        get_property(description GLOBAL PROPERTY _IMLUI_FEATURE_DESCRIPTION_${feature})
        string(APPEND features "        {\"${feature}\", R\"imlui(${description})imlui\"},\n")
        get_property(names GLOBAL PROPERTY _IMLUI_FEATURE_NAMES_${feature})
        foreach(name IN LISTS names)
            string(APPEND entries "        {FeatureName::Kind::Lua, \"${name}\", \"${feature}\"},\n")
        endforeach()
        get_property(permissions GLOBAL PROPERTY _IMLUI_FEATURE_PERMISSIONS_${feature})
        foreach(name IN LISTS permissions)
            string(APPEND entries "        {FeatureName::Kind::Permission, \"${name}\", \"${feature}\"},\n")
        endforeach()
    endforeach()
    if(entries)
        set(body "static constexpr FeatureName names[]{\n${entries}    };\n    return names;")
    else()
        set(body "return {};")
    endif()
    if(features)
        set(features_body "static constexpr DeclaredFeature features[]{\n${features}    };\n    return features;")
    else()
        set(features_body "return {};")
    endif()
    file(CONFIGURE OUTPUT ${file} CONTENT [=[
// Generated by cmake/ImluiFeatures.cmake: every feature this build declared, with its description, its Lua names and
// its permissions, linked or not: for the errors of a program that doesn't link one and for its editor definitions.
// Do not edit.
module imlui.features.linked;

import std;

namespace imlui {

std::span<const FeatureName> declaredFeatureNames() {
    @body@
}

std::span<const DeclaredFeature> declaredFeatures() {
    @features_body@
}

} // namespace imlui
]=] @ONLY)
endfunction()

# The lines of imluiAddons.cmake (_imlui_write_addons_declarations) that declare imlui's own features, as installed,
# appended to <text_var>.
function(_imlui_append_feature_declarations text_var)
    set(text "${${text_var}}")
    get_property(features GLOBAL PROPERTY IMLUI_FEATURES_DECLARED)
    foreach(name IN LISTS features)
        get_property(target GLOBAL PROPERTY _IMLUI_ADDON_EXPORT_feature_${name})
        if(NOT target)
            continue()
        endif()
        get_property(module GLOBAL PROPERTY _IMLUI_FEATURE_MODULE_${name})
        get_property(entry GLOBAL PROPERTY _IMLUI_FEATURE_ENTRY_${name})
        get_property(depends GLOBAL PROPERTY _IMLUI_FEATURE_DEPENDS_${name})
        get_property(controls GLOBAL PROPERTY _IMLUI_FEATURE_CONTROLS_${name})
        set(extra "")
        if(depends)
            list(JOIN depends " " depends)
            string(APPEND extra " DEPENDS ${depends}")
        endif()
        get_property(names GLOBAL PROPERTY _IMLUI_FEATURE_NAMES_${name})
        if(names)
            list(JOIN names " " names)
            string(APPEND extra " NAMES ${names}")
        endif()
        if(controls)
            string(APPEND extra " CONTROLS")
        endif()
        get_property(description GLOBAL PROPERTY _IMLUI_FEATURE_DESCRIPTION_${name})
        if(description)
            string(APPEND extra " DESCRIPTION [==[${description}]==]")
        endif()
        string(APPEND text "imlui_add_feature(${name} TARGET ${target} MODULE ${module} ENTRY ${entry}${extra})\n")
        get_property(permissions GLOBAL PROPERTY _IMLUI_FEATURE_PERMISSIONS_${name})
        foreach(permission IN LISTS permissions)
            get_property(lines GLOBAL PROPERTY _IMLUI_PERMISSION_MANIFEST_${permission})
            set(manifest "")
            foreach(line IN LISTS lines)
                string(APPEND manifest " [==[${line}]==]")
            endforeach()
            if(manifest)
                set(manifest " MANIFEST${manifest}")
            endif()
            string(APPEND text "imlui_feature_permission(${name} ${permission}${manifest})\n")
        endforeach()
        get_property(dirs GLOBAL PROPERTY _IMLUI_FEATURE_ANDROID_JAVA_${name})
        get_property(class GLOBAL PROPERTY _IMLUI_FEATURE_ANDROID_CLASS_${name})
        if(dirs OR class)
            set(android "")
            list(LENGTH dirs count)
            if(count GREATER 0)
                string(APPEND android " JAVA")
                math(EXPR last "${count} - 1")
                foreach(i RANGE ${last})
                    # Where cmake/ImluiInstall.cmake copies it, next to imluiAddons.cmake.
                    string(APPEND android " \"\${CMAKE_CURRENT_LIST_DIR}/android/features/${name}/java${i}\"")
                endforeach()
            endif()
            if(class)
                string(APPEND android " CLASS ${class}")
            endif()
            string(APPEND text "imlui_feature_android(${name}${android})\n")
        endif()
    endforeach()
    # Then the features' looks, after the skins and features they join.
    foreach(name IN LISTS features)
        get_property(looks GLOBAL PROPERTY _IMLUI_FEATURE_LOOKS_${name})
        foreach(skin IN LISTS looks)
            get_property(target GLOBAL PROPERTY _IMLUI_ADDON_EXPORT_look_${name}_${skin})
            if(NOT target)
                continue()
            endif()
            get_property(module GLOBAL PROPERTY _IMLUI_FEATURE_LOOK_MODULE_${name}_${skin})
            get_property(entry GLOBAL PROPERTY _IMLUI_FEATURE_LOOK_ENTRY_${name}_${skin})
            string(APPEND text "imlui_add_feature_look(${name} ${skin} TARGET ${target} MODULE ${module} "
                               "ENTRY ${entry})\n")
        endforeach()
    endforeach()
    set(${text_var} "${text}" PARENT_SCOPE)
endfunction()

function(imlui_feature_permission feature name)
    cmake_parse_arguments(PARSE_ARGV 2 arg "" "" "MANIFEST")
    set(caller "imlui_feature_permission(${feature} ${name})")
    if(arg_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "${caller}: unknown arguments ${arg_UNPARSED_ARGUMENTS}")
    endif()
    get_property(declared GLOBAL PROPERTY IMLUI_FEATURES_DECLARED)
    if(NOT feature IN_LIST declared)
        message(FATAL_ERROR "${caller}: no feature '${feature}' (declare it with imlui_feature first)")
    endif()
    if(NOT name MATCHES "^[a-z][a-z0-9_]*$")
        message(FATAL_ERROR "${caller}: a permission's name is lowercase letters, digits and _")
    endif()
    get_property(owner GLOBAL PROPERTY _IMLUI_PERMISSION_FEATURE_${name})
    if(owner AND NOT owner STREQUAL feature)
        message(FATAL_ERROR "${caller}: the permission '${name}' is already the ${owner} feature's")
    endif()
    get_property(permissions GLOBAL PROPERTY _IMLUI_FEATURE_PERMISSIONS_${feature})
    list(APPEND permissions ${name})
    list(REMOVE_DUPLICATES permissions)
    set_property(GLOBAL PROPERTY _IMLUI_FEATURE_PERMISSIONS_${feature} ${permissions})
    set_property(GLOBAL PROPERTY _IMLUI_PERMISSION_FEATURE_${name} ${feature})
    set_property(GLOBAL PROPERTY _IMLUI_PERMISSION_MANIFEST_${name} "${arg_MANIFEST}")
endfunction()

function(imlui_feature_android feature)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "CLASS" "JAVA")
    set(caller "imlui_feature_android(${feature})")
    if(arg_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "${caller}: unknown arguments ${arg_UNPARSED_ARGUMENTS}")
    endif()
    get_property(declared GLOBAL PROPERTY IMLUI_FEATURES_DECLARED)
    if(NOT feature IN_LIST declared)
        message(FATAL_ERROR "${caller}: no feature '${feature}' (declare it with imlui_feature first)")
    endif()
    if(arg_CLASS AND NOT arg_CLASS MATCHES "^[A-Za-z_][A-Za-z0-9_]*(\\.[A-Za-z_][A-Za-z0-9_]*)+$")
        message(FATAL_ERROR "${caller}: CLASS '${arg_CLASS}' isn't a Java class's full name (org.example.MyFeature)")
    endif()
    set(dirs "")
    foreach(dir IN LISTS arg_JAVA)
        cmake_path(ABSOLUTE_PATH dir BASE_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} NORMALIZE)
        if(NOT IS_DIRECTORY "${dir}")
            message(FATAL_ERROR "${caller}: JAVA '${dir}' isn't a folder")
        endif()
        list(APPEND dirs ${dir})
    endforeach()
    set_property(GLOBAL PROPERTY _IMLUI_FEATURE_ANDROID_JAVA_${feature} "${dirs}")
    set_property(GLOBAL PROPERTY _IMLUI_FEATURE_ANDROID_CLASS_${feature} "${arg_CLASS}")
    _imlui_addon_is_own(own)
    set_property(GLOBAL PROPERTY _IMLUI_FEATURE_ANDROID_OWN_${feature} ${own})
endfunction()

# The Android side of an app's features <features> (imlui_add_app, cmake/ImluiAndroid.cmake): their Java files in
# <java_out>, and <work>/java/org/imlui/ImluiFeatures.java, the class ImluiActivity asks for its features (one instance
# of each imlui_feature_android CLASS, in <features>' order), in <class_file_out>.
function(_imlui_feature_android_sources java_out class_file_out work features)
    set(java "")
    set(entries "")
    foreach(feature IN LISTS features)
        get_property(dirs GLOBAL PROPERTY _IMLUI_FEATURE_ANDROID_JAVA_${feature})
        foreach(dir IN LISTS dirs)
            file(GLOB_RECURSE files CONFIGURE_DEPENDS ${dir}/*.java)
            list(APPEND java ${files})
        endforeach()
        get_property(class GLOBAL PROPERTY _IMLUI_FEATURE_ANDROID_CLASS_${feature})
        if(class)
            string(APPEND entries "            new ${class}(),\n")
        endif()
    endforeach()
    set(file ${work}/java/org/imlui/ImluiFeatures.java)
    file(CONFIGURE OUTPUT ${file} CONTENT [=[
// Generated by imlui_add_app (cmake/ImluiFeatures.cmake): the Java side of the optional features this app links
// (imlui_feature_android's CLASS). Do not edit.
package org.imlui;

final class ImluiFeatures {
    private ImluiFeatures() {}

    static ImluiActivity.Feature[] create() {
        return new ImluiActivity.Feature[] {
@entries@        };
    }
}
]=] @ONLY)
    set(${java_out} ${java} PARENT_SCOPE)
    set(${class_file_out} ${file} PARENT_SCOPE)
endfunction()
