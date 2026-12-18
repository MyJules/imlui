# The size budget's check (test size.budget, tests/size/CMakeLists.txt): weighs the probes and compares them with the
# budget of the build's toolchain (budget.cmake).
#
#   cmake -DTOOLCHAIN=<text> [-DSDL_CONFIG=<SDL_build_config.h>] -DBUDGET=<budget.cmake>
#         -DPROGRAMS=<probe>=<file>[*<file>...]|... -P check_size.cmake
#
# SDL_CONFIG (Linux): SDL's generated build configuration; the video drivers it defines (X11, WAYLAND, KMSDRM) are added
# to the toolchain as " SDL <drivers>" (" SDL no windows" without any), as they depend on the dev packages the build
# machine has. SDL writes it at generate time, so it is read here rather than at configure.
#
# A probe's size is its file's, or the sum of its files' (`*` between them: a web probe's .wasm and .js).
#
# A probe fails when it is heavier than its budget by more than the margin: the core and the program with every
# feature by 1% (at least 16 KB), a feature by 5% (at least 8 KB) of its own weight. Lighter by more than the margin
# passes with a note, so a saving can be locked in. Prints the measured values as budget.cmake lines either way; the
# budget changes only by hand.

if(SDL_CONFIG)
    if(NOT EXISTS "${SDL_CONFIG}")
        message(FATAL_ERROR "size budget: no ${SDL_CONFIG} (SDL's build configuration): build the probes first "
                            "(cmake --build <build> --target imlui_size_probes)")
    endif()
    file(STRINGS "${SDL_CONFIG}" defines REGEX "^#define SDL_VIDEO_DRIVER_(X11|WAYLAND|KMSDRM) 1$")
    set(drivers "")
    foreach(define IN LISTS defines)
        string(REGEX REPLACE "^#define SDL_VIDEO_DRIVER_([A-Z0-9]+) 1$" "\\1" driver "${define}")
        list(APPEND drivers ${driver})
    endforeach()
    if(NOT drivers)
        set(drivers "no windows")
    endif()
    list(JOIN drivers " " drivers)
    string(APPEND TOOLCHAIN " SDL ${drivers}")
endif()

set(_size_budgets "")
# imlui_size_budget(TOOLCHAIN <text> CORE <bytes> ALL <bytes> FEATURES <name> <bytes> ...): budget.cmake's entries.
function(imlui_size_budget)
    cmake_parse_arguments(PARSE_ARGV 0 arg "" "TOOLCHAIN;CORE;ALL" "FEATURES")
    if(arg_TOOLCHAIN STREQUAL TOOLCHAIN)
        set(budget_found ON PARENT_SCOPE)
        set(budget_core ${arg_CORE} PARENT_SCOPE)
        set(budget_all ${arg_ALL} PARENT_SCOPE)
        set(budget_features ${arg_FEATURES} PARENT_SCOPE)
    endif()
endfunction()
set(budget_found OFF)
include(${BUDGET})

# The probes' sizes.
string(REPLACE "|" ";" programs "${PROGRAMS}")
set(names "")
foreach(entry IN LISTS programs)
    string(FIND "${entry}" "=" at)
    string(SUBSTRING "${entry}" 0 ${at} name)
    math(EXPR at "${at} + 1")
    string(SUBSTRING "${entry}" ${at} -1 files)
    string(REPLACE "*" ";" files "${files}")
    set(size_${name} 0)
    foreach(file IN LISTS files)
        if(NOT EXISTS "${file}")
            message(FATAL_ERROR "size budget: no ${file}: build the probes first (cmake --build <build> --target "
                                "imlui_size_probes)")
        endif()
        file(SIZE "${file}" size)
        math(EXPR size_${name} "${size_${name}} + ${size}")
    endforeach()
    list(APPEND names ${name})
endforeach()
list(REMOVE_ITEM names core all)

function(kb out bytes)
    math(EXPR whole "${bytes} / 1024")
    set(${out} "${whole} KB" PARENT_SCOPE)
endfunction()

# The measured values, as budget.cmake takes them.
set(lines "imlui_size_budget(TOOLCHAIN \"${TOOLCHAIN}\"\n                  CORE ${size_core} ALL ${size_all}\n                  FEATURES")
foreach(name IN LISTS names)
    math(EXPR weight_${name} "${size_${name}} - ${size_core}")
    string(APPEND lines " ${name} ${weight_${name}}")
endforeach()
string(APPEND lines ")")

if(NOT budget_found)
    message("size budget: skipped: budget.cmake has none for the toolchain \"${TOOLCHAIN}\". To add one, append:\n"
            "${lines}")
    return()
endif()

set(report "")
set(failures "")
set(notes "")
# check(<what> <actual> <budget> <percent> <floor bytes>)
function(check what actual budget percent floor)
    math(EXPR margin "${budget} * ${percent} / 100")
    if(margin LESS floor)
        set(margin ${floor})
    endif()
    math(EXPR over "${actual} - ${budget}")
    kb(actual_kb ${actual})
    kb(budget_kb ${budget})
    kb(margin_kb ${margin})
    set(line "  ${what}: ${actual} B (${actual_kb}), budget ${budget} B (${budget_kb}) + ${margin_kb}")
    if(over GREATER margin)
        kb(over_kb ${over})
        set(failures "${failures}${line}: ${over_kb} over\n" PARENT_SCOPE)
    elseif(over LESS 0)
        math(EXPR under "0 - ${over}")
        if(under GREATER margin)
            kb(under_kb ${under})
            set(notes "${notes}${line}: ${under_kb} under\n" PARENT_SCOPE)
        endif()
    endif()
    set(report "${report}${line}\n" PARENT_SCOPE)
endfunction()

check("the core (imlui_size_core)" ${size_core} ${budget_core} 1 16384)
check("every feature (imlui_size_all)" ${size_all} ${budget_all} 1 16384)
foreach(name IN LISTS names)
    list(FIND budget_features ${name} at)
    if(at EQUAL -1)
        string(APPEND failures "  ${name}: no budget for this feature: add it\n")
        continue()
    endif()
    math(EXPR at "${at} + 1")
    list(GET budget_features ${at} budget)
    check("${name}" ${weight_${name}} ${budget} 5 8192)
endforeach()

message("size budget for ${TOOLCHAIN}:\n${report}")
if(notes)
    message("Lighter than the budget (lower it to keep the saving: the lines below):\n${notes}")
endif()
if(failures)
    message(FATAL_ERROR "Heavier than the budget:\n${failures}\nFind what grew (docs/architecture.md, \"Binary "
                        "size\", how to measure). If the growth is meant, replace the toolchain's entry in "
                        "tests/size/budget.cmake with:\n${lines}")
endif()
message("The measured values:\n${lines}")
