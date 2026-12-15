# The size budget (docs/development.md, "Size budget"): what the core and each optional feature weigh in a shipped
# program, checked against tests/size/budget.cmake so a change that makes them heavier fails instead of going unseen.
# Ship builds only (Release, no dev paths, embedded files, no sanitizers: the clang-ship preset): in any other build the
# sizes mean nothing, and no probe is built.
#
# The probes: one program (probe.cpp, the smallest app, made by imlui_add_app with Material and its icons, as an app
# is) linked without features (imlui_size_core), with each feature alone (imlui_size_<feature>) and with all of them
# (imlui_size_all). A feature's weight is its probe's size less the core's. Never run, only weighed: test
# `size.budget` (label `size`), run by tools/check.ps1's size stage.
if(NOT CMAKE_BUILD_TYPE STREQUAL "Release" OR IMLUI_DEV_PATHS OR NOT IMLUI_EMBED_RESOURCES OR IMLUI_SANITIZERS
   OR EMSCRIPTEN OR ANDROID)
    return()
endif()

set(features notifications charts audio filedialogs markdown calendar colorpicker table docking keyhints)
set(probes core ${features} all)
set(programs "")
foreach(probe IN LISTS probes)
    if(probe STREQUAL "core")
        set(chosen "")
    elseif(probe STREQUAL "all")
        set(chosen ${features})
    else()
        set(chosen ${probe})
    endif()
    imlui_add_app(imlui_size_${probe} probe.cpp BACKENDS gui SKINS material ICONS material FEATURES ${chosen})
    imlui_set_warnings(imlui_size_${probe})
    imlui_set_hardening(imlui_size_${probe})
    list(APPEND programs "${probe}=$<TARGET_FILE:imlui_size_${probe}>")
endforeach()
list(TRANSFORM probes PREPEND imlui_size_ OUTPUT_VARIABLE probe_targets)
add_custom_target(imlui_size_probes DEPENDS ${probe_targets})
imlui_tidy_depends(${probe_targets})

# The toolchain the sizes belong to: another compiler or standard library gives other sizes, so a budget is kept per
# toolchain, and a build whose toolchain has none skips the check.
set(toolchain "${CMAKE_SYSTEM_NAME} ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")
if(CMAKE_CXX_SIMULATE_ID)
    string(APPEND toolchain " ${CMAKE_CXX_SIMULATE_ID} ${CMAKE_CXX_SIMULATE_VERSION}")
endif()
string(REPLACE ";" "|" programs "${programs}")
add_test(NAME size.budget
         COMMAND ${CMAKE_COMMAND} "-DTOOLCHAIN=${toolchain}" -DBUDGET=${CMAKE_CURRENT_SOURCE_DIR}/budget.cmake
                 "-DPROGRAMS=${programs}" -P ${CMAKE_CURRENT_SOURCE_DIR}/check_size.cmake)
set_tests_properties(size.budget PROPERTIES LABELS size SKIP_REGULAR_EXPRESSION "size budget: skipped")
