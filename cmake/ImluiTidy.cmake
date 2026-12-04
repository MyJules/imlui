# The `tidy` target: runs clang-tidy (the naming checks in .clang-tidy) on every module and implementation unit in src/,
# every module in tools/, and the tests: the test files, their support modules, the test host, the fuzz targets and
# the benchmark (tests/**/*.cpp and *.cppm, but the package consumer, which a package test builds in a tree of its
# own). It fails on any finding (--warnings-as-errors=*). Only when imlui is the top-level project (CMakeLists.txt):
# an app has its own checks.
#
#   cmake --build build/clang-debug --target tidy
#
# clang-tidy reads the compile commands of this build (CMAKE_EXPORT_COMPILE_COMMANDS) and the module BMIs they
# reference, so the target depends on the targets that build them: the BMIs are current when it runs. Each file is
# its own command, so Ninja runs them in parallel; a file is checked again when it, or any module (the library),
# changed. See docs/development.md, "clang-tidy".
include_guard(GLOBAL)
find_program(IMLUI_CLANG_TIDY NAMES clang-tidy)
if(NOT IMLUI_CLANG_TIDY)
    message(STATUS "clang-tidy not found: no `tidy` target")
    return()
endif()

file(GLOB_RECURSE IMLUI_TIDY_FILES CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/src/*.cppm ${PROJECT_SOURCE_DIR}/src/*.cpp)
file(GLOB_RECURSE IMLUI_TIDY_TOOL_FILES CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/tools/*.cppm)
list(APPEND IMLUI_TIDY_FILES ${IMLUI_TIDY_TOOL_FILES})
# imlui_pack_lib, not the tool: the BMIs of tools/ are what clang-tidy reads, and the executables aren't built when
# IMLUI_HOST_TOOLS_DIR provides them.
set(IMLUI_TIDY_DEPENDS imlui imlui_pack_lib)
if(TARGET imlui_tests)
    # Every file of the tests' targets is in this build's compile commands. The package consumer
    # (tests/package/consumer/) isn't: a package test configures it as a project of its own.
    file(GLOB_RECURSE IMLUI_TIDY_TEST_FILES CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/tests/*.cpp
                                                              ${PROJECT_SOURCE_DIR}/tests/*.cppm)
    list(FILTER IMLUI_TIDY_TEST_FILES EXCLUDE REGEX "/tests/package/")
    if(NOT TARGET imlui_bench)
        list(FILTER IMLUI_TIDY_TEST_FILES EXCLUDE REGEX "/tests/bench/")
    endif()
    list(APPEND IMLUI_TIDY_FILES ${IMLUI_TIDY_TEST_FILES})
    # The test tree's targets, as tests/ names them (imlui_tidy_depends: the tests, their support library, the test
    # host, the UI test apps, the benchmark, every fuzz target), so a new one is never missed here.
    get_property(IMLUI_TIDY_TEST_DEPENDS GLOBAL PROPERTY IMLUI_TIDY_DEPENDS)
    list(APPEND IMLUI_TIDY_DEPENDS imlui_testing ${IMLUI_TIDY_TEST_DEPENDS})
else()
    # imlui_testing (src/testing/) is built only with the tests here: without them its files have no compile commands.
    list(FILTER IMLUI_TIDY_FILES EXCLUDE REGEX "/src/testing/")
endif()

# Each file runs through ImluiTidyFile.cmake, which tolerates clang-tidy 22.1.7's crash in
# readability-identifier-naming (an access violation on some modules, which ones depending on the BMIs; see
# docs/development.md, "clang-tidy") with a warning, and fails on any finding or other error.
set(IMLUI_TIDY_STAMPS)
foreach(file IN LISTS IMLUI_TIDY_FILES)
    file(RELATIVE_PATH rel ${PROJECT_SOURCE_DIR} ${file})
    set(stamp ${PROJECT_BINARY_DIR}/tidy/${rel}.stamp)
    set(command ${CMAKE_COMMAND} -DTIDY=${IMLUI_CLANG_TIDY} -DBUILD=${PROJECT_BINARY_DIR} -DFILE=${file}
                -P ${CMAKE_CURRENT_LIST_DIR}/ImluiTidyFile.cmake)
    add_custom_command(
        OUTPUT ${stamp}
        COMMAND ${command}
        COMMAND ${CMAKE_COMMAND} -E touch ${stamp}
        DEPENDS ${file} ${PROJECT_SOURCE_DIR}/.clang-tidy ${CMAKE_CURRENT_LIST_DIR}/ImluiTidyFile.cmake ${IMLUI_TIDY_DEPENDS}
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
        COMMENT "clang-tidy ${rel}"
        VERBATIM
    )
    list(APPEND IMLUI_TIDY_STAMPS ${stamp})
endforeach()

add_custom_target(tidy DEPENDS ${IMLUI_TIDY_STAMPS})
