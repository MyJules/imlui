# Compiles one shader for every renderer (imlui_add_shader in cmake/ImluiShaders.cmake runs it):
#
#   cmake -DSOURCE=<file.slang> -DMODULES=<folder> -DSTAGE=fragment|vertex -DFORMS=<spirv,dxil,glsl>
#         -DMODULE=<name> -DNAMESPACE=<name> -DOUTPUT=<file.cppm> -DWORK=<folder> -DTOOLS=<folder>
#         -DPACK=<imlui_shader_pack> -P ImluiCompileShader.cmake
#
#   slangc             the source as SPIR-V 1.0 (Vulkan 1.0, which is what SDL_GPU asks for) and, with DXC's library, as
#                      DXIL for shader model 6.0 (SDL_GPU's)
#   imlui_shader_pack  refuses what breaks a rule (docs/development.md, "Writing a shader"); the SPIR-V as GLSL, and all
#                      of it, compressed, as the C++ module OUTPUT (WORK's file of its name)
#   glslang            the GLSL, as OpenGL 3.3 and ES 3.0 get it: a mistake shows here, not on a phone
#
# Included, it is the function shader_digest alone.
include(${CMAKE_CURRENT_LIST_DIR}/ImluiShaderTools.cmake)

# shader_digest(<out> <file.slang> <modules folder>)
#   What the compiled forms come from: the source, the modules it may import and the tools' versions, whatever the line
#   ends of the checkout. It is in the first line of the module, so a source changed alone is noticed without the tools.
function(shader_digest out source modules)
    file(GLOB imported "${modules}/*.slang")
    list(SORT imported)
    set(all "${IMLUI_SHADER_TOOL_VERSIONS}\n")
    foreach(file IN ITEMS "${source}" LISTS imported)
        file(READ "${file}" text)
        string(REPLACE "\r\n" "\n" text "${text}")
        string(APPEND all "${text}")
    endforeach()
    string(SHA256 digest "${all}")
    set(${out} ${digest} PARENT_SCOPE)
endfunction()

if(NOT CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE)
    return()
endif()

function(run_tool)
    execute_process(COMMAND ${ARGV} RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE output)
    if(NOT output STREQUAL "")
        message("${output}") # alone: with FATAL_ERROR, CMake would wrap the lines
    endif()
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "${SOURCE} doesn't compile${hint}")
    endif()
endfunction()

string(REPLACE "," ";" forms "${FORMS}")
file(MAKE_DIRECTORY "${WORK}")
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Windows")
    set(dxc_dir ${TOOLS}/dxc/bin/x64)
else()
    set(dxc_dir ${TOOLS}/dxc/lib)
endif()
set(slangc "${TOOLS}/slang/bin/slangc" "${SOURCE}" -I "${MODULES}" -entry main -stage ${STAGE} -g0)
set(pack_args --source "${SOURCE}")
if("spirv" IN_LIST forms)
    # Warning 50011 says that SPIR-V 1.0 is old.
    run_tool(${slangc} -target spirv -profile spirv_1_0 -O2 -warnings-disable 50011 -o "${WORK}/shader.spv")
    if(STAGE STREQUAL "fragment")
        run_tool("${PACK}" --check "${WORK}/shader.spv")
    endif()
    list(APPEND pack_args --spirv "${WORK}/shader.spv")
endif()
if("dxil" IN_LIST forms)
    # A warning stops it here, after the rules have said what they know better.
    run_tool(${slangc} -target dxil -profile sm_6_0 -warnings-as-errors all -dxc-path "${dxc_dir}"
             -Xdxc... -Qstrip_debug -Qstrip_reflect -X. -o "${WORK}/shader.dxil")
    list(APPEND pack_args --dxil "${WORK}/shader.dxil")
endif()
if("glsl" IN_LIST forms)
    list(APPEND pack_args --glsl "${WORK}")
endif()

shader_digest(digest "${SOURCE}" "${MODULES}")
cmake_path(GET SOURCE FILENAME source_name)
cmake_path(GET OUTPUT FILENAME output_name)
run_tool("${PACK}" ${MODULE} ${NAMESPACE}
         "Made from shaders/${source_name} by the target imlui_shaders, not to be edited: ${digest}"
         "${WORK}/${output_name}" ${pack_args})
if("glsl" IN_LIST forms)
    set(hint ": OpenGL 3.3 and ES 3.0 have to take it too (docs/development.md, \"Writing a shader\")")
    foreach(version IN ITEMS 330 300)
        run_tool("${TOOLS}/glslang/bin/glslang" -S frag "${WORK}/${version}.frag")
    endforeach()
endif()
