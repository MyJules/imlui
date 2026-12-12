# One configure-time skin check (CMakeLists.txt next to this file): configures the stand-in project with
# IMLUI_CMAKE_SKINS_CASE=<CASE> in <WORK>, with the parent build's generator and compiler. Without EXPECT the configure
# must succeed and print "cmake_skins <CASE>: ok", and EXPECT_OUTPUT and not EXPECT_ABSENT when given; with EXPECT it
# must fail with an error that contains EXPECT (CMake wraps an error's lines: whitespace is compared as one space).
#
#   cmake -DCASE=<case> -DSOURCE=<imlui source> -DWORK=<folder> -DGENERATOR=<...> -DMAKE_PROGRAM=<...>
#         -DCXX_COMPILER=<...> [-DEXPECT=<text> | [-DEXPECT_OUTPUT=<text>] [-DEXPECT_ABSENT=<text>]] -P run.cmake
file(REMOVE_RECURSE ${WORK})
execute_process(COMMAND ${CMAKE_COMMAND} -S ${CMAKE_CURRENT_LIST_DIR} -B ${WORK} -G ${GENERATOR}
                        -DCMAKE_MAKE_PROGRAM=${MAKE_PROGRAM} -DCMAKE_CXX_COMPILER=${CXX_COMPILER}
                        -DIMLUI_SOURCE_DIR=${SOURCE} -DIMLUI_CMAKE_SKINS_CASE=${CASE}
                RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE out)
string(REGEX REPLACE "[ \t\r\n]+" " " flat "${out}")
if(DEFINED EXPECT)
    string(REGEX REPLACE "[ \t\r\n]+" " " EXPECT "${EXPECT}")
    string(FIND "${flat}" "${EXPECT}" found)
    if(result EQUAL 0 OR found EQUAL -1)
        message("${out}")
        message(FATAL_ERROR "cmake_skins ${CASE}: the configure didn't fail with '${EXPECT}'")
    endif()
else()
    string(FIND "${flat}" "cmake_skins ${CASE}: ok" found)
    if(NOT result EQUAL 0 OR found EQUAL -1)
        message("${out}")
        message(FATAL_ERROR "cmake_skins ${CASE}: the configure failed or didn't check its case")
    endif()
    if(DEFINED EXPECT_OUTPUT)
        string(REGEX REPLACE "[ \t\r\n]+" " " EXPECT_OUTPUT "${EXPECT_OUTPUT}")
        string(FIND "${flat}" "${EXPECT_OUTPUT}" found)
        if(found EQUAL -1)
            message("${out}")
            message(FATAL_ERROR "cmake_skins ${CASE}: the configure didn't print '${EXPECT_OUTPUT}'")
        endif()
    endif()
    if(DEFINED EXPECT_ABSENT)
        string(FIND "${flat}" "${EXPECT_ABSENT}" found)
        if(NOT found EQUAL -1)
            message("${out}")
            message(FATAL_ERROR "cmake_skins ${CASE}: the configure printed '${EXPECT_ABSENT}'")
        endif()
    endif()
endif()
file(REMOVE_RECURSE ${WORK})
