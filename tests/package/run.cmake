# One package test (tests/CMakeLists.txt): configures, builds and runs the consumer app (tests/package/consumer) with
# imlui added in one MODE, with the parent build's generator, compilers and build type. The consumer's build folder is
# kept between runs (only the first run builds everything). The executable is then run like a shipped one: copied
# with the files next to it (its .pak, DLLs) into an empty folder, with IMLUI_DEV_PATHS=0 (only packages that aren't
# embedded read their source folders) and IMLUI_EXIT_AFTER_FRAMES (exit code 1 on a script error). Fails unless it
# exits with 0 and logged no error. In every mode consumer_skins, consumer_material, consumer_fluent, consumer_plain
# and consumer_no_skins (the skins and icon packs a program links) must exit with 0, and the consumer's own GoogleTest
# executable (consumer_gtest, linking imlui::gtest_main) and the skin test kit on its own skin
# (consumer_plain_skin_tests, imlui_add_skin_tests) must run and pass. With imlui added from source (subdirectory,
# fetchcontent), consumer_ui_tests (the app's UI tests, taking its skins with imlui_add_ui_tests' APP) must pass too.
# With imlui added by add_subdirectory or find_package, the consumer is also configured with IMLUI_CONSUMER_UNCHOSEN
# (a program that links imlui::imlui and chooses no skin), in a folder of its own: the configure must fail, naming it.
# With find_package, unchosen_subdir/ (imlui found in a subdirectory, a program there that chooses none) must fail too.
#
#   cmake -DMODE=<subdirectory|fetchcontent|find_package|fetchcontent_find> -DSOURCE=<imlui source> -DWORK=<folder>
#         -DGENERATOR=<...> -DMAKE_PROGRAM=<...> -DC_COMPILER=<...> -DCXX_COMPILER=<...> -DBUILD_TYPE=<...>
#         [-DPREFIX=<installed imlui>] [-DMSVC_RUNTIME=<...>] [-DOWN_DEPS=ON] [-DSANITIZERS=<list>] [-DPACK=ON]
#         [-DC_FLAGS=<...>] [-DCXX_FLAGS=<...>] [-DEXE_LINKER_FLAGS=<...>] [-DBUILD_RPATH=<...>]
#         -P run.cmake
#
# The flags are the parent build's CMAKE_<...>: they choose the standard library (`-stdlib=libc++` in the
# clang-linux-debug preset), which the consumer must share with the imlui it links, as it must share the MSVC runtime.
#
# PACK: the consumer is configured with IMLUI_PACK_RESOURCES=ON and IMLUI_DEV_PATHS=OFF, so its files (and, unless
# imlui is installed, the library's) are in .pak archives next to it, which are copied with it.
set(consumer ${CMAKE_CURRENT_LIST_DIR}/consumer)
set(build ${WORK}/build)

set(args -G ${GENERATOR} -DCMAKE_MAKE_PROGRAM=${MAKE_PROGRAM} -DCMAKE_C_COMPILER=${C_COMPILER}
         -DCMAKE_CXX_COMPILER=${CXX_COMPILER} -DCMAKE_BUILD_TYPE=${BUILD_TYPE}
         -DIMLUI_CONSUMER_MODE=${MODE} -DIMLUI_SOURCE_DIR=${SOURCE})
if(MSVC_RUNTIME)
    list(APPEND args -DCMAKE_MSVC_RUNTIME_LIBRARY=${MSVC_RUNTIME})
endif()
foreach(var C_FLAGS CXX_FLAGS EXE_LINKER_FLAGS BUILD_RPATH)
    if(NOT "${${var}}" STREQUAL "")
        list(APPEND args "-DCMAKE_${var}=${${var}}")
    endif()
endforeach()
if(OWN_DEPS)
    list(APPEND args -DIMLUI_CONSUMER_OWN_DEPS=ON)
endif()
if(SANITIZERS)
    list(APPEND args -DIMLUI_SANITIZERS=${SANITIZERS})
endif()
if(PREFIX)
    # An installed imlui embeds its own files; the app's are embedded too, so the executable runs on its own.
    list(APPEND args -DCMAKE_PREFIX_PATH=${PREFIX} -DIMLUI_DEV_PATHS=OFF)
endif()
if(PACK)
    list(APPEND args -DIMLUI_DEV_PATHS=OFF -DIMLUI_EMBED_RESOURCES=OFF -DIMLUI_PACK_RESOURCES=ON)
endif()

function(run)
    execute_process(COMMAND ${ARGN} RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE out)
    if(NOT result EQUAL 0)
        message("${out}")
        message(FATAL_ERROR "failed (${result}): ${ARGN}")
    endif()
endfunction()

message("configuring the consumer (${MODE}) in ${build}")
run(${CMAKE_COMMAND} -S ${consumer} -B ${build} ${args})
message("building")
run(${CMAKE_COMMAND} --build ${build})

set(dir ${WORK}/run)
file(REMOVE_RECURSE ${dir})
file(MAKE_DIRECTORY ${dir})
file(GLOB files ${build}/out/*.exe ${build}/out/consumer ${build}/out/*.pak ${build}/out/*.dll)
file(COPY ${files} DESTINATION ${dir})
set(exe consumer)
if(CMAKE_HOST_WIN32)
    set(exe consumer.exe)
endif()
set(ENV{IMLUI_DEV_PATHS} 0)
# What the app's main.lua expects of `debug`: an installed imlui gives scripts debug.traceback alone, whatever the
# build it was installed from; one built with the app as a subproject follows the app's IMLUI_DEV_PATHS (ON here).
if(PREFIX OR PACK)
    set(ENV{IMLUI_CONSUMER_FULL_DEBUG} 0)
else()
    set(ENV{IMLUI_CONSUMER_FULL_DEBUG} 1)
endif()
set(ENV{IMLUI_EXIT_AFTER_FRAMES} 5)
execute_process(COMMAND ${dir}/${exe} WORKING_DIRECTORY ${dir} RESULT_VARIABLE result OUTPUT_VARIABLE out
                ERROR_VARIABLE out TIMEOUT 90)
message("${out}")
if(NOT result EQUAL 0)
    message(FATAL_ERROR "the consumer exited with '${result}'")
endif()
foreach(level error critical)
    string(FIND "${out}" "] [${level}]" found)
    if(NOT found EQUAL -1)
        message(FATAL_ERROR "the consumer logged an error")
    endif()
endforeach()

# The skins and icon packs of a program that chooses both (Fluent first), of a Material-only one, of a Fluent-only one,
# of one with the app's own skin alone, of one with none, and (imlui added from source) of the app's UI tests, which
# take the app's (skins_check.cpp). And one whose C++ looks at a camera's pictures (frames_check.cpp).
set(checks consumer_skins consumer_material consumer_fluent consumer_plain consumer_no_skins consumer_frames)
if(MODE STREQUAL "subdirectory" OR MODE STREQUAL "fetchcontent")
    list(APPEND checks consumer_ui_tests)
endif()
foreach(check IN LISTS checks)
    execute_process(COMMAND ${build}/out/${check} WORKING_DIRECTORY ${build}/out RESULT_VARIABLE result
                    OUTPUT_VARIABLE out ERROR_VARIABLE out TIMEOUT 90)
    message("${out}")
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "${check} exited with '${result}'")
    endif()
endforeach()

# The app's own GoogleTest executable (imlui::gtest_main) runs and passes.
execute_process(COMMAND ${build}/out/consumer_gtest WORKING_DIRECTORY ${build}/out RESULT_VARIABLE result
                OUTPUT_VARIABLE out ERROR_VARIABLE out TIMEOUT 90)
message("${out}")
string(FIND "${out}" "[  PASSED  ] 1 test." passed)
if(NOT result EQUAL 0 OR passed EQUAL -1)
    message(FATAL_ERROR "the consumer's GoogleTest executable exited with '${result}'")
endif()

# The skin test kit on the app's skin: every check passes (and there are checks: a test per check).
execute_process(COMMAND ${build}/out/consumer_plain_skin_tests WORKING_DIRECTORY ${build}/out RESULT_VARIABLE result
                OUTPUT_VARIABLE out ERROR_VARIABLE out TIMEOUT 600)
message("${out}")
string(REGEX MATCH "\\[  PASSED  \\] ([0-9]+) tests" passed "${out}")
if(NOT result EQUAL 0 OR NOT CMAKE_MATCH_1 GREATER 1)
    message(FATAL_ERROR "the skin test kit on the consumer's skin exited with '${result}'")
endif()

# A program that chooses no skin stops the configure (cmake/ImluiSkins.cmake's deferred check), with an error that names
# it and shows how to choose, rather than failing to link.
if(MODE STREQUAL "subdirectory" OR MODE STREQUAL "find_package")
    message("configuring the consumer with a program that chooses no skin (${MODE}) in ${WORK}/unchosen")
    execute_process(COMMAND ${CMAKE_COMMAND} -S ${consumer} -B ${WORK}/unchosen ${args} -DIMLUI_CONSUMER_UNCHOSEN=ON
                    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE out)
    string(REGEX REPLACE "[ \t\r\n]+" " " flat "${out}") # CMake wraps the message's lines
    string(FIND "${flat}" "these programs link imlui but chose no skins: consumer_unchosen (" named)
    string(FIND "${flat}" "imlui_set_skins(consumer_unchosen material)" fix)
    if(result EQUAL 0 OR named EQUAL -1 OR fix EQUAL -1)
        message("${out}")
        message(FATAL_ERROR "a program that chooses no skin didn't stop the configure with the expected error")
    endif()
    file(REMOVE_RECURSE ${WORK}/unchosen)
endif()

# imlui found by a find_package() in a subdirectory: its imported targets aren't visible at the top level, so the check
# deferred to that subdirectory's end must name the program (unchosen_subdir/).
if(MODE STREQUAL "find_package")
    message("configuring a project that finds imlui in a subdirectory and chooses no skin, in ${WORK}/unchosen_subdir")
    execute_process(COMMAND ${CMAKE_COMMAND} -S ${CMAKE_CURRENT_LIST_DIR}/unchosen_subdir -B ${WORK}/unchosen_subdir
                            ${args}
                    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE out)
    string(REGEX REPLACE "[ \t\r\n]+" " " flat "${out}")
    string(FIND "${flat}" "these programs link imlui but chose no skins: subdir_unchosen (app/CMakeLists.txt)" named)
    if(result EQUAL 0 OR named EQUAL -1)
        message("${out}")
        message(FATAL_ERROR "a program in a subdirectory that found imlui and chose no skin didn't stop the configure")
    endif()
    file(REMOVE_RECURSE ${WORK}/unchosen_subdir)
endif()
