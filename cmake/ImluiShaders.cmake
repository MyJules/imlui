# Shaders in Slang, one source for every renderer (docs/development.md, "Shaders"). The compiled forms are C++ modules
# checked in next to what uses them, so no plain build compiles a shader, downloads a compiler or needs one:
#
#   cmake --build build/clang-debug --target imlui_shaders        makes them again, after a change of a shader
#   cmake --build build/clang-debug --target imlui_shaders_check  fails when they aren't what the sources give
#
# The first of either fetches the compilers (cmake/ImluiShaderTools.cmake: about 110 MB on Windows, 105 on Linux) into
# IMLUI_SHADER_TOOLS_DIR and builds imlui_shader_pack (tools/shaders/). Windows and Linux write the same bytes.
#
#   imlui_add_shader(<file.slang> MODULE <name> NAMESPACE <name> OUTPUT <file.cppm>
#                    [STAGE fragment|vertex] [FORMS spirv dxil glsl])
#       Adds the shader to both targets. OUTPUT is the module <name>, with a constant for each form in NAMESPACE (one zstd
#       frame each: imlui.image.shader_picture's PictureShader takes them so). STAGE: fragment by default. FORMS: all of
#       them by default; spirv is Vulkan's, dxil Direct3D 12's, glsl OpenGL's (made from spirv; fragment shaders alone).
#       Nothing when imlui is a subproject, or cross-compiling: the checked-in modules are taken as they are.
include_guard(GLOBAL)
include(${CMAKE_CURRENT_LIST_DIR}/ImluiShaderTools.cmake)

set(IMLUI_SHADER_TOOLS_DIR ${PROJECT_SOURCE_DIR}/build/shader-tools/${CMAKE_HOST_SYSTEM_NAME} CACHE PATH
    "Where the target imlui_shaders keeps the shader compilers it fetches")

# The targets, in imlui's own build: the shaders' below hang on them.
if(PROJECT_IS_TOP_LEVEL AND NOT CMAKE_CROSSCOMPILING)
    add_custom_target(imlui_shaders)
    add_custom_target(imlui_shaders_check)
endif()

function(imlui_add_shader source)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "MODULE;NAMESPACE;OUTPUT;STAGE" "FORMS")
    if(arg_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "imlui_add_shader(${source}): unknown arguments: ${arg_UNPARSED_ARGUMENTS}")
    endif()
    foreach(needed IN ITEMS MODULE NAMESPACE OUTPUT)
        if(NOT arg_${needed})
            message(FATAL_ERROR "imlui_add_shader(${source}): no ${needed}")
        endif()
    endforeach()
    cmake_path(ABSOLUTE_PATH source BASE_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} NORMALIZE)
    cmake_path(ABSOLUTE_PATH arg_OUTPUT BASE_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} NORMALIZE)
    if(NOT EXISTS "${source}")
        message(FATAL_ERROR "imlui_add_shader(${source}): no such file")
    endif()
    if(NOT arg_STAGE)
        set(arg_STAGE fragment)
    endif()
    if(NOT arg_STAGE MATCHES "^(fragment|vertex)$")
        message(FATAL_ERROR "imlui_add_shader(${source}): STAGE is fragment or vertex, not ${arg_STAGE}")
    endif()
    if(NOT arg_FORMS)
        set(arg_FORMS spirv dxil glsl)
    endif()
    foreach(form IN LISTS arg_FORMS)
        if(NOT form MATCHES "^(spirv|dxil|glsl)$")
            message(FATAL_ERROR "imlui_add_shader(${source}): FORMS are spirv, dxil and glsl, not ${form}")
        endif()
    endforeach()
    if("glsl" IN_LIST arg_FORMS AND NOT ("spirv" IN_LIST arg_FORMS AND arg_STAGE STREQUAL "fragment"))
        message(FATAL_ERROR "imlui_add_shader(${source}): glsl is made from spirv, for a fragment shader")
    endif()
    if(NOT TARGET imlui_shaders)
        return()
    endif()

    # For the test that needs no compiler (tests/shaders_current.cmake).
    set_property(GLOBAL APPEND PROPERTY _IMLUI_SHADERS "${source}|${arg_OUTPUT}")

    set(modules ${PROJECT_SOURCE_DIR}/src/imlui/image/shaders)
    file(GLOB imported CONFIGURE_DEPENDS ${modules}/*.slang)
    set(compile ${PROJECT_SOURCE_DIR}/cmake/ImluiCompileShader.cmake)
    string(MAKE_C_IDENTIFIER ${arg_MODULE} name)
    set(work ${CMAKE_CURRENT_BINARY_DIR}/shaders/${name})
    cmake_path(GET arg_OUTPUT FILENAME output_name)
    set(made ${work}/${output_name})
    list(JOIN arg_FORMS "," forms)
    add_custom_command(
        OUTPUT ${made}
        COMMAND ${CMAKE_COMMAND} -DSOURCE=${source} -DMODULES=${modules} -DSTAGE=${arg_STAGE} -DFORMS=${forms}
                -DMODULE=${arg_MODULE} -DNAMESPACE=${arg_NAMESPACE} -DOUTPUT=${arg_OUTPUT} -DWORK=${work}
                -DTOOLS=${IMLUI_SHADER_TOOLS_DIR} -DPACK=$<TARGET_FILE:imlui_shader_pack> -P ${compile}
        DEPENDS ${source} ${imported} ${compile} ${PROJECT_SOURCE_DIR}/cmake/ImluiShaderTools.cmake imlui_shader_pack
        COMMENT "Compiling the shader ${arg_MODULE}"
        VERBATIM
    )
    add_custom_target(imlui_shader_${name} DEPENDS ${made})
    add_custom_target(imlui_shader_${name}_update
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${made} ${arg_OUTPUT}
        VERBATIM)
    add_custom_target(imlui_shader_${name}_check
        COMMAND ${CMAKE_COMMAND} -E compare_files --ignore-eol ${made} ${arg_OUTPUT}
        COMMENT "Is ${output_name} what its shader gives? (If not: build the target imlui_shaders)"
        VERBATIM)
    add_dependencies(imlui_shader_${name}_update imlui_shader_${name})
    add_dependencies(imlui_shader_${name}_check imlui_shader_${name})
    add_dependencies(imlui_shaders imlui_shader_${name}_update)
    add_dependencies(imlui_shaders_check imlui_shader_${name}_check)
endfunction()
