# The programs that compile shaders, for the one who changes a shader: their versions, where each comes from, and the
# download. Included for the versions (cmake/ImluiCompileShader.cmake, tests/shaders_current.cmake), and run by the
# target imlui_shader_tools (cmake/ImluiShaders.cmake) to fetch them; a plain build does neither.
#
#   cmake -DDIR=<folder> -P ImluiShaderTools.cmake
#
# Each is downloaded once, checked against the SHA-256 here, and unpacked into <DIR>/<name>. A new version: change it
# and its hashes here, build the target imlui_shaders, run the shaders' tests, commit all of it together.
#   slang        slangc, the compiler of Slang (Apache-2.0 with the LLVM exception)
#   dxc          DirectXShaderCompiler, which slangc has write DXIL (LLVM's license, NCSA; dxil: Microsoft's)
#   glslang      checks the GLSL as a driver would (BSD-3-Clause and others)
#   spirv-cross  SPIR-V to GLSL, in source: it has no releases with programs (Apache-2.0)
set(IMLUI_SLANG_VERSION 2026.24.2)
set(IMLUI_DXC_VERSION 1.10.2611)
set(IMLUI_GLSLANG_VERSION 16.7.0)
set(IMLUI_SPIRV_CROSS_VERSION 1.4.370.0)
# What the compiled forms are made with, in their digest.
set(IMLUI_SHADER_TOOL_VERSIONS "slang ${IMLUI_SLANG_VERSION}, dxc ${IMLUI_DXC_VERSION}, spirv-cross ${IMLUI_SPIRV_CROSS_VERSION}")

if(NOT CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE)
    return()
endif()

if(NOT DIR)
    message(FATAL_ERROR "ImluiShaderTools.cmake: no -DDIR=<folder>")
endif()

# fetch_tool(<name> <version> <url> <sha256> [<pattern>...])
#   Unpacks the archive into <DIR>/<name>, all of it or what the patterns name. <DIR>/<name>/.version says it is there.
function(fetch_tool name version url sha256)
    set(folder ${DIR}/${name})
    if(EXISTS "${folder}/.version")
        file(READ "${folder}/.version" there)
        if(there STREQUAL "${version} ${sha256}")
            return()
        endif()
    endif()
    message(STATUS "Fetching ${name} ${version}")
    set(archive ${DIR}/${name}.download)
    file(DOWNLOAD ${url} "${archive}" STATUS status TLS_VERIFY ON)
    list(GET status 0 code)
    if(NOT code EQUAL 0)
        file(REMOVE "${archive}")
        list(GET status 1 reason)
        message(FATAL_ERROR "${url}: ${reason}")
    endif()
    file(SHA256 "${archive}" got)
    if(NOT got STREQUAL sha256)
        file(REMOVE "${archive}")
        message(FATAL_ERROR "${url}: its SHA-256 is ${got}, not ${sha256}")
    endif()
    file(REMOVE_RECURSE "${folder}")
    set(patterns "")
    if(ARGN)
        set(patterns PATTERNS ${ARGN})
    endif()
    file(ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${folder}" ${patterns})
    file(REMOVE "${archive}")
    file(WRITE "${folder}/.version" "${version} ${sha256}")
endfunction()

cmake_host_system_information(RESULT processor QUERY OS_PLATFORM)
if(NOT CMAKE_HOST_SYSTEM_NAME MATCHES "^(Windows|Linux)$" OR NOT processor MATCHES "^(AMD64|x86_64)$")
    message(FATAL_ERROR "The shader compilers are fetched for Windows and Linux on x86-64 alone")
endif()

file(MAKE_DIRECTORY "${DIR}")
set(github https://github.com)
set(slang ${github}/shader-slang/slang/releases/download/v${IMLUI_SLANG_VERSION}/slang-${IMLUI_SLANG_VERSION})
set(dxc ${github}/microsoft/DirectXShaderCompiler/releases/download/v${IMLUI_DXC_VERSION})
set(glslang ${github}/KhronosGroup/glslang/releases/download/${IMLUI_GLSLANG_VERSION}/glslang-${IMLUI_GLSLANG_VERSION})
# Without slang-llvm, three quarters of it, which is for running Slang on the CPU.
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Windows")
    fetch_tool(slang ${IMLUI_SLANG_VERSION} ${slang}-windows-x86_64.tar.gz
               b02d0ed88d9268734266d41f42b9b813aa55df7aef0d7356bce8f27eaf14bf60
               bin/slangc.exe bin/slang.dll bin/slang-compiler.dll bin/slang-glslang.dll bin/slang-rt.dll LICENSE)
    fetch_tool(dxc ${IMLUI_DXC_VERSION} ${dxc}/dxc_2026_11_26.zip
               c3a3a2ae487b80907671eb2b141749a875fe316f50de228d1bf20eb96374f113)
    fetch_tool(glslang ${IMLUI_GLSLANG_VERSION} ${glslang}-windows-x86_64-release.zip
               33ac52645145fe2f31f4d7bd451d9b5b8843a38d43efb8945aab49cc9fe28ae1 bin/glslang.exe)
else()
    fetch_tool(slang ${IMLUI_SLANG_VERSION} ${slang}-linux-x86_64.tar.gz
               3f44ec49175057f46ec4391d632c0ee32088e44c84b621694f744684cf39bafc
               bin/slangc lib/libslang-compiler.so* lib/libslang-glslang* lib/libslang-rt.so* LICENSE)
    fetch_tool(dxc ${IMLUI_DXC_VERSION} ${dxc}/linux_dxc_2026_11_25.x86_x64.tar.gz
               71ee050836a94a9086dd8dfae37c7aa82e7bec55743f4601c3c38d6fb648f005)
    fetch_tool(glslang ${IMLUI_GLSLANG_VERSION} ${glslang}-linux-x86_64-release.tar.gz
               d0b5b4e5c49555481787cbe609dc1852e5b3c2c077d2ff2c1c1286f2d8697b9c bin/glslang)
endif()
fetch_tool(spirv-cross ${IMLUI_SPIRV_CROSS_VERSION}
           ${github}/KhronosGroup/SPIRV-Cross/archive/refs/tags/vulkan-sdk-${IMLUI_SPIRV_CROSS_VERSION}.tar.gz
           b18cbcbc564ba21853e2d77956de949157cf70cf50928a7f97a5287e70494093)
# The build compares times: what it takes from here is as new as this run.
file(GLOB spirv_cross_sources "${DIR}/spirv-cross/*/spirv_*.cpp")
file(TOUCH ${spirv_cross_sources} "${DIR}/fetched")
