// What imlui_shader_pack does with SPIR-V: takes the names out, and writes a fragment shader as OpenGL's GLSL with
// SPIRV-Cross (fetched by cmake/ImluiShaderTools.cmake).
module;

#include "spirv_glsl.hpp"

export module imlui.tools.spirv_glsl;

import std;

export namespace imlui::tools {

/// SPIR-V without what is only for debuggers: names, sources, lines. What spirv-opt --strip-debug does.
[[nodiscard]] std::vector<std::uint32_t> withoutNames(std::span<const std::uint32_t> spirv);

struct PictureGlsl {
    std::string text; ///< without #version and precision; OpenGL 3.3's and ES 3.0's alike
    int textures = 0; ///< the places a renderer has to fill
};

/// The GLSL of a fragment shader that checkPictureSpirv() (imlui.tools.shader_rules) takes: its planes are T0 to T2,
/// its constants C, an array of vec4, its inputs `tint` and `uv`, which is what imlui.platform.opengl_shader_pictures
/// looks for.
[[nodiscard]] PictureGlsl pictureGlsl(std::vector<std::uint32_t> spirv);

} // namespace imlui::tools

module :private;

namespace imlui::tools {

namespace {

constexpr std::size_t spirvHeaderWords = 5;

/// A line without its indentation, and no empty ones.
std::string withoutIndentation(std::string_view glsl) {
    std::string out;
    for (const auto part : glsl | std::views::split('\n')) {
        std::string_view line{part};
        line.remove_prefix(std::min(line.find_first_not_of(' '), line.size()));
        if (line.empty() || line.starts_with("#version")) continue;
        out += line;
        out += '\n';
    }
    return out;
}

} // namespace

std::vector<std::uint32_t> withoutNames(std::span<const std::uint32_t> spirv) {
    const auto head = spirv.first(std::min(spirv.size(), spirvHeaderWords));
    std::vector<std::uint32_t> out{head.begin(), head.end()};
    for (std::size_t at = spirvHeaderWords; at < spirv.size();) {
        const std::size_t words = std::clamp<std::size_t>(spirv[at] >> 16, 1, spirv.size() - at);
        switch (spirv[at] & 0xFFFF) {
        case spv::OpSourceContinued:
        case spv::OpSource:
        case spv::OpSourceExtension:
        case spv::OpName:
        case spv::OpMemberName:
        case spv::OpString:
        case spv::OpLine:
        case spv::OpNoLine:
        case spv::OpModuleProcessed: break;
        default: out.append_range(spirv.subspan(at, words));
        }
        at += words;
    }
    return out;
}

PictureGlsl pictureGlsl(std::vector<std::uint32_t> spirv) {
    spirv_cross::CompilerGLSL compiler{std::move(spirv)};
    auto options = compiler.get_common_options();
    options.version = 330;
    options.es = false;
    options.enable_420pack_extension = false;
    options.relax_nan_checks = true;
    compiler.set_common_options(options);

    PictureGlsl made;
    const auto resources = compiler.get_shader_resources();
    for (const auto& texture : resources.sampled_images) {
        const std::uint32_t binding = compiler.get_decoration(texture.id, spv::DecorationBinding);
        made.textures = std::max(made.textures, static_cast<int>(binding) + 1);
        compiler.set_name(texture.id, std::format("T{}", binding));
    }
    for (const auto& block : resources.uniform_buffers) { // one at most
        compiler.flatten_buffer_block(block.id);
        compiler.set_name(block.base_type_id, "C");
    }
    for (const auto& input : resources.stage_inputs)
        compiler.set_name(input.id, compiler.get_decoration(input.id, spv::DecorationLocation) == 0 ? "tint" : "uv");
    for (const auto& output : resources.stage_outputs)
        compiler.set_name(output.id, "result");
    made.text = withoutIndentation(compiler.compile());
    return made;
}

} // namespace imlui::tools
