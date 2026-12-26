# What the shader compilers and imlui_shader_pack make of tests/shaders/ (the target imlui_shader_rules_check, a part of
# imlui_shaders_check: it needs the compilers). refused/*.slang break a rule of docs/development.md, "Writing a shader",
# each: they don't compile, and the reason has the text of their first line, `// refused: <text>`. taken/*.slang do.
#
#   cmake -DMODULES=<folder> -DWORK=<folder> -DTOOLS=<folder> -DPACK=<imlui_shader_pack> -DROOT=<imlui's folder>
#         -P shader_rules_run.cmake
set(wrong "")
# The example of the documentation is one of them, word for word.
file(READ ${ROOT}/docs/development.md documentation)
file(READ ${CMAKE_CURRENT_LIST_DIR}/shaders/taken/gray.slang example)
string(FIND "${documentation}" "${example}" at)
if(at EQUAL -1)
    string(APPEND wrong "\ngray.slang isn't the example of docs/development.md, \"Writing a shader\"")
endif()
file(GLOB sources ${CMAKE_CURRENT_LIST_DIR}/shaders/*/*.slang)
foreach(source IN LISTS sources)
    cmake_path(GET source STEM name)
    execute_process(COMMAND ${CMAKE_COMMAND} -DSOURCE=${source} -DMODULES=${MODULES} -DSTAGE=fragment
                            -DFORMS=spirv,dxil,glsl -DMODULE=test.${name} -DNAMESPACE=test -DOUTPUT=${name}.cppm
                            -DWORK=${WORK}/${name} -DTOOLS=${TOOLS} -DPACK=${PACK}
                            -P ${ROOT}/cmake/ImluiCompileShader.cmake
                    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE output)
    if(source MATCHES "/taken/")
        if(NOT result EQUAL 0)
            string(APPEND wrong "\n${name} is refused:\n${output}")
        endif()
        continue()
    endif()
    file(STRINGS "${source}" first LIMIT_COUNT 1)
    string(REPLACE "// refused: " "" reason "${first}")
    string(REGEX REPLACE "[ \n]+" " " output "${output}") # CMake wraps the lines
    string(FIND "${output}" "${reason}" at)
    if(result EQUAL 0)
        string(APPEND wrong "\n${name} is taken")
    elseif(at EQUAL -1)
        string(APPEND wrong "\n${name} isn't refused for \"${reason}\":\n${output}")
    endif()
endforeach()
list(LENGTH sources count)
if(wrong OR count EQUAL 0)
    message("${wrong}")
    message(FATAL_ERROR "The shaders of tests/shaders/ aren't taken and refused as they say")
endif()
message(STATUS "${count} shaders are taken and refused as they say")
