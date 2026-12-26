// What imlui_shader_pack does with SPIR-V: takes the names out, checks that a fragment shader keeps to
// imlui.image.shader_picture's places, and writes it as OpenGL's GLSL with SPIRV-Cross (fetched by
// cmake/ImluiShaderTools.cmake).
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

/// The GLSL of a fragment shader: its planes are T0 to T2, its constants C, an array of vec4, its inputs `tint` and
/// `uv`, which is what imlui.platform.opengl_shader_pictures looks for. The reason when it has something else.
[[nodiscard]] std::expected<PictureGlsl, std::string> pictureGlsl(std::vector<std::uint32_t> spirv);

} // namespace imlui::tools

module :private;

namespace imlui::tools {

namespace {

constexpr std::size_t spirvHeaderWords = 5;
constexpr std::uint32_t mostPlaces = 3;           ///< ShaderPicture::mostPlanes
constexpr std::size_t mostConstantBytes = 4 * 16; ///< ShaderPicture::mostConstants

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

std::expected<PictureGlsl, std::string> pictureGlsl(std::vector<std::uint32_t> spirv) {
    spirv_cross::CompilerGLSL compiler{std::move(spirv)};
    auto options = compiler.get_common_options();
    options.version = 330;
    options.es = false;
    options.enable_420pack_extension = false;
    options.relax_nan_checks = true;
    compiler.set_common_options(options);

    PictureGlsl made;
    const auto resources = compiler.get_shader_resources();
    const auto placeOf = [&](const spirv_cross::Resource& resource) {
        return std::pair{compiler.get_decoration(resource.id, spv::DecorationDescriptorSet),
                         compiler.get_decoration(resource.id, spv::DecorationBinding)};
    };
    for (const auto& texture : resources.sampled_images) {
        const auto [set, binding] = placeOf(texture);
        if (set != 2 || binding >= mostPlaces)
            return std::unexpected{std::format("a texture in set {}, binding {}: a picture's are plane0 to plane2 of "
                                               "shader_picture",
                                               set, binding)};
        made.textures = std::max(made.textures, static_cast<int>(binding) + 1);
        compiler.set_name(texture.id, std::format("T{}", binding));
    }
    if (resources.uniform_buffers.size() > 1) return std::unexpected{"more than one block of constants"};
    for (const auto& block : resources.uniform_buffers) {
        const auto [set, binding] = placeOf(block);
        if (set != 3 || binding != 0)
            return std::unexpected{std::format("the constants are in set {}, binding {}, not in 3, 0", set, binding)};
        const std::size_t size = compiler.get_declared_struct_size(compiler.get_type(block.base_type_id));
        if (size > mostConstantBytes)
            return std::unexpected{std::format("{} bytes of constants: {} is the most", size, mostConstantBytes)};
        compiler.flatten_buffer_block(block.id);
        compiler.set_name(block.base_type_id, "C");
    }
    if (!resources.separate_images.empty() || !resources.storage_buffers.empty() || !resources.storage_images.empty() ||
        !resources.push_constant_buffers.empty())
        return std::unexpected{"something other than shader_picture's planes and a block of constants"};
    for (const auto& input : resources.stage_inputs) {
        const std::uint32_t location = compiler.get_decoration(input.id, spv::DecorationLocation);
        if (location > 1) return std::unexpected{"an input that shader_picture's Pixel doesn't have"};
        compiler.set_name(input.id, location == 0 ? "tint" : "uv");
    }
    for (const auto& output : resources.stage_outputs)
        compiler.set_name(output.id, "result");
    made.text = withoutIndentation(compiler.compile());
    return made;
}

} // namespace imlui::tools
