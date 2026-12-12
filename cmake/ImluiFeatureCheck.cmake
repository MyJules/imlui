# The build step that checks an app's scripts for features its program doesn't link (_imlui_feature_check in
# ImluiFeatures.cmake). First asks the program its own names: it runs with --lua-defs <DEFS>, as the Lua definitions
# step does, and writes own_names.txt there (the features' names it registered itself, a singleton or an element type).
# Then imlui_rc --check-features reads the manifest's scripts, less those names. A program that can't say (it failed,
# or took longer than a program that only registers should) is reported once and its scripts aren't checked.
#
#   cmake -DPROGRAM=<command> -DDEFS=<dir> -DRC=<imlui_rc> -DMANIFEST=<file> -DNAMES=<file> -DSTAMP=<file>
#         [-DSTRICT=ON] -P ImluiFeatureCheck.cmake
file(REMOVE ${DEFS}/own_names.txt)
execute_process(COMMAND ${PROGRAM} --lua-defs ${DEFS} RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE out
                TIMEOUT 60)
if(NOT result EQUAL 0 OR NOT EXISTS ${DEFS}/own_names.txt)
    string(STRIP "${out}" out)
    message("imlui: ${PROGRAM} --lua-defs didn't give its own names (${result}), so the scripts of ${MANIFEST} aren't "
            "checked for features it doesn't link\n${out}")
    file(WRITE ${STAMP} "not checked\n")
    file(WRITE ${STAMP}.d "${STAMP}: ${MANIFEST}\n")
    return()
endif()
set(strict "")
if(STRICT)
    set(strict --strict)
endif()
execute_process(COMMAND ${RC} --check-features ${strict} --own ${DEFS}/own_names.txt ${MANIFEST} ${NAMES} ${STAMP}
                RESULT_VARIABLE result)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "imlui: ${MANIFEST}'s scripts use features the program doesn't link (above)")
endif()
