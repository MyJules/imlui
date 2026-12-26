// imlui_shader_pack: a shader's compiled forms as a C++ module (cmake/ImluiCompileShader.cmake runs it).
//
//   imlui_shader_pack <module> <namespace> <note> <out.cppm> [--spirv <file>] [--dxil <file>] [--glsl <folder>]
//
// The module has each form as one zstd frame, `spirv`, `dxil` and `glsl`, and with GLSL `textures`, how many the shader
// takes. <note> is its first comment. --glsl makes the GLSL of the SPIR-V, and writes it into <folder> as OpenGL 3.3
// (330.frag) and ES 3.0 (300.frag) are given it, for a compiler to check.
import std;

import imlui.tools.source_files;
import imlui.tools.spirv_glsl;
import zstd.compress;

namespace {

namespace fs = std::filesystem;
using imlui::tools::pathFromUtf8;

int failed(std::string_view why) {
    std::println(std::cerr, "imlui_shader_pack: {}", why);
    return 1;
}

bool writeText(const fs::path& file, std::string_view text) {
    std::string error;
    const bool written = imlui::tools::replaceFile(file, std::as_bytes(std::span{text}), &error);
    if (!written) (void)failed(error);
    return written;
}

/// `code` compressed, as an array's definition.
std::string arrayOf(std::string_view name, std::span<const std::byte> code) {
    const auto frame = zstd::compress(code);
    if (!frame) throw std::runtime_error{"zstd failed"};
    std::println("  {}: {} bytes, {} compressed", name, code.size(), frame->size());
    std::string out = std::format("inline constexpr std::uint8_t {}[] = {{", name);
    std::size_t line = 1000;
    for (const std::byte byte : *frame) {
        const std::string next = std::format("{},", std::to_integer<int>(byte));
        if (line + next.size() > 118) {
            out += "\n    ";
            line = 4;
        }
        out += next;
        line += next.size();
    }
    return out + "\n};\n";
}

int runShaderPack(std::vector<std::string> args) {
    if (args.size() < 6 || args.size() % 2 != 0) return failed("wrong arguments (see tools/shaders/shader_pack.cpp)");
    std::map<std::string, fs::path> given;
    for (std::size_t i = 4; i < args.size(); i += 2)
        given[args[i]] = pathFromUtf8(args[i + 1]);

    std::string forms;
    if (given.contains("--spirv")) {
        const auto file = imlui::tools::readFile(given["--spirv"]);
        if (!file || file->size() % 4 != 0) return failed("no SPIR-V");
        std::vector<std::uint32_t> words(file->size() / 4);
        std::memcpy(words.data(), file->data(), file->size());
        words = imlui::tools::withoutNames(words);
        forms += '\n' + arrayOf("spirv", std::as_bytes(std::span{words}));
        if (given.contains("--glsl")) {
            const auto glsl = imlui::tools::pictureGlsl(std::move(words));
            if (!glsl) return failed(glsl.error());
            forms += '\n' + arrayOf("glsl", std::as_bytes(std::span{glsl->text}));
            forms += std::format("\ninline constexpr int textures = {};\n", glsl->textures);
            // The fronts of imlui.platform.opengl_shader_pictures.
            if (!writeText(given["--glsl"] / "330.frag", "#version 330\n" + glsl->text) ||
                !writeText(given["--glsl"] / "300.frag",
                           "#version 300 es\nprecision highp float;\nprecision highp sampler2D;\n" + glsl->text))
                return 1;
        }
    }
    if (given.contains("--dxil")) {
        const auto file = imlui::tools::readFile(given["--dxil"]);
        if (!file) return failed("no DXIL");
        forms += '\n' + arrayOf("dxil", *file);
    }

    const std::string text = std::format("// {}\nexport module {};\n\nimport std;\n\n// clang-format off\n"
                                         "export namespace {} {{\n{}\n}} // namespace {}\n// clang-format on\n",
                                         args[2], args[0], args[1], forms, args[1]);
    return writeText(pathFromUtf8(args[3]), text) ? 0 : 1;
}

} // namespace

#if defined(_WIN32)
int wmain(int argc, wchar_t** argv) { return imlui::tools::toolMain("imlui_shader_pack", argc, argv, runShaderPack); }
#else
int main(int argc, char** argv) { return imlui::tools::toolMain("imlui_shader_pack", argc, argv, runShaderPack); }
#endif
