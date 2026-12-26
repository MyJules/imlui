# Build-time resource tools (see cmake/ImluiResources.cmake and docs/architecture.md, "Resources"):
#
#   imlui_rc    embeds files into a generated C++ module (imlui_add_resources). Doesn't depend on the imlui library,
#               which embeds its own Lua and fonts with it.
#   imlui_pack  builds .pak archives (imlui_add_pak). Uses the archive format from the imlui library.
#
# And imlui_shader_pack (shaders/), which the targets imlui_shaders and imlui_shaders_check alone build and run. What it
# refuses is in lib/ (shader_rules.cppm), where the tests have it without the shader compilers.
#
# The first two read the same Lua resource manifests (imlui.tools.resource_manifest, evaluated with the vendored Lua through
# the `lua` wrapper module, library imlui_lua; patterns from imlui.resources.glob, library imlui_glob, which the
# library also uses to serve only a manifest's files from a dev source folder), write the same Ninja dependency files
# (imlui.tools.depfile) and encode files the same way (imlui.tools.resource_encoding: zstd when it saves enough). They
# run on the build machine, so they are built with the same toolchain as everything else. A cross-compiling build
# (Android) can't run what it builds: it runs build-machine copies from IMLUI_HOST_TOOLS_DIR (cmake/ImluiResources.cmake
# defines imlui::imlui_rc and imlui::imlui_pack from there), and here only the two libraries are defined, built only
# when something links them (the tests' archive round trips, the fuzz targets).

add_library(imlui_resource_tools STATIC)
target_sources(imlui_resource_tools
    PUBLIC
        FILE_SET CXX_MODULES
        BASE_DIRS ${CMAKE_CURRENT_SOURCE_DIR}/lib
        FILES
            lib/zstd_compress.cppm
            lib/resource_encoding.cppm
            lib/encoding_cache.cppm
            lib/source_files.cppm
            lib/depfile.cppm
            lib/lua_tokens.cppm
            lib/feature_scan.cppm
            lib/translation_scan.cppm
            lib/resource_manifest.cppm
            lib/rc.cppm
            lib/shader_rules.cppm
)
target_link_libraries(imlui_resource_tools PUBLIC imlui_lua imlui_glob PRIVATE ext::zstd_compress)
target_compile_features(imlui_resource_tools PUBLIC cxx_std_23)
imlui_set_warnings(imlui_resource_tools)
imlui_set_hardening(imlui_resource_tools)

# The .pak writer is a library too, so the tests can round-trip archives through it.
add_library(imlui_pack_lib STATIC)
target_sources(imlui_pack_lib
    PUBLIC
        FILE_SET CXX_MODULES
        BASE_DIRS ${CMAKE_CURRENT_SOURCE_DIR}
        FILES pack.cppm
)
# imlui_core, not imlui: the archive format, not the library's own files (so editing them never rebuilds the tool).
target_link_libraries(imlui_pack_lib PUBLIC imlui_core imlui_resource_tools)
imlui_set_warnings(imlui_pack_lib)
imlui_set_hardening(imlui_pack_lib)

# ------------------------------------------------------------------ imlui_shader_pack (cmake/ImluiShaders.cmake)
# Only for who changes a shader, so nothing of it is in `all`: SPIRV-Cross comes with the first build of the target.
if(TARGET imlui_shaders)
    set(spirv_cross_dir ${IMLUI_SHADER_TOOLS_DIR}/spirv-cross/SPIRV-Cross-vulkan-sdk-${IMLUI_SPIRV_CROSS_VERSION})
    set(spirv_cross_sources spirv_cfg.cpp spirv_cross.cpp spirv_cross_parsed_ir.cpp spirv_glsl.cpp spirv_parser.cpp)
    list(TRANSFORM spirv_cross_sources PREPEND ${spirv_cross_dir}/)
    add_custom_command(
        OUTPUT ${IMLUI_SHADER_TOOLS_DIR}/fetched ${spirv_cross_sources}
        COMMAND ${CMAKE_COMMAND} -DDIR=${IMLUI_SHADER_TOOLS_DIR} -P ${PROJECT_SOURCE_DIR}/cmake/ImluiShaderTools.cmake
        DEPENDS ${PROJECT_SOURCE_DIR}/cmake/ImluiShaderTools.cmake
        COMMENT "Fetching the shader compilers"
        VERBATIM
    )
    add_custom_target(imlui_shader_tools DEPENDS ${IMLUI_SHADER_TOOLS_DIR}/fetched)

    add_library(imlui_spirv_cross STATIC EXCLUDE_FROM_ALL ${spirv_cross_sources})
    target_include_directories(imlui_spirv_cross SYSTEM PUBLIC ${spirv_cross_dir})
    set_target_properties(imlui_spirv_cross PROPERTIES CXX_SCAN_FOR_MODULES OFF)
    target_compile_options(imlui_spirv_cross PRIVATE -w)
    add_dependencies(imlui_spirv_cross imlui_shader_tools)

    add_executable(imlui_shader_pack EXCLUDE_FROM_ALL shaders/shader_pack.cpp)
    target_sources(imlui_shader_pack PRIVATE FILE_SET CXX_MODULES BASE_DIRS ${CMAKE_CURRENT_SOURCE_DIR}/shaders
                                             FILES shaders/spirv_glsl.cppm)
    target_link_libraries(imlui_shader_pack PRIVATE imlui_resource_tools imlui_spirv_cross)
    add_dependencies(imlui_shader_pack imlui_shader_tools)
    imlui_set_warnings(imlui_shader_pack)
    imlui_set_hardening(imlui_shader_pack)
endif()

# The tools came from IMLUI_HOST_TOOLS_DIR (imported): nothing to build here, and the libraries only on demand.
if(TARGET imlui::imlui_rc)
    set_target_properties(imlui_resource_tools imlui_pack_lib PROPERTIES EXCLUDE_FROM_ALL ON)
    return()
endif()

add_executable(imlui_rc rc.cpp)
add_executable(imlui::imlui_rc ALIAS imlui_rc) # the name imlui_add_resources runs (an installed package's too)
target_link_libraries(imlui_rc PRIVATE imlui_resource_tools)
imlui_set_warnings(imlui_rc)
imlui_set_hardening(imlui_rc)

add_executable(imlui_pack pack.cpp)
add_executable(imlui::imlui_pack ALIAS imlui_pack) # the name imlui_add_pak runs (an installed package's too)
target_link_libraries(imlui_pack PRIVATE imlui_pack_lib)
imlui_set_warnings(imlui_pack)
imlui_set_hardening(imlui_pack)
