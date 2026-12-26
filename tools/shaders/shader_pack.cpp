// imlui_shader_pack: a shader's compiled forms as a C++ module (cmake/ImluiCompileShader.cmake runs it).
//
//   imlui_shader_pack --check <file>
//   imlui_shader_pack <module> <namespace> <note> <out.cppm> [--source <file.slang>] [--spirv <file>] [--dxil <file>]
//                     [--glsl <folder>]
//
// The first fails when a picture's fragment shader, in SPIR-V, breaks a rule (imlui.tools.shader_rules): before the
// other forms are made, whose compilers would say it in words of their own.
//
// The module has each form as one zstd frame, `spirv`, `dxil` and `glsl`, and with GLSL `textures`, how many the shader
// takes; of --source its public constants. <note> is its first comment. --glsl makes the GLSL of the SPIR-V, and writes
// it into <folder> as OpenGL 3.3 (330.frag) and ES 3.0 (300.frag) are given it, for a compiler to check.
import std;

import imlui.tools.shader_rules;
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

int refusedByRule(std::string_view why) {
    return failed(std::format("{} (docs/development.md, \"Writing a shader\")", why));
}

/// Empty when it can't be read.
std::vector<std::uint32_t> spirvOf(const fs::path& path) {
    const auto file = imlui::tools::readFile(path);
    if (!file || file->size() % 4 != 0) return {};
    std::vector<std::uint32_t> words(file->size() / 4);
    std::memcpy(words.data(), file->data(), file->size());
    return words;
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
    if (args.size() == 2 && args[0] == "--check") {
        const std::vector<std::uint32_t> words = spirvOf(pathFromUtf8(args[1]));
        if (words.empty()) return failed("no SPIR-V");
        const auto fine = imlui::tools::checkPictureSpirv(words);
        return fine ? 0 : refusedByRule(fine.error());
    }
    if (args.size() < 6 || args.size() % 2 != 0) return failed("wrong arguments (see tools/shaders/shader_pack.cpp)");
    std::map<std::string, fs::path> given;
    for (std::size_t i = 4; i < args.size(); i += 2)
        given[args[i]] = pathFromUtf8(args[i + 1]);

    std::string forms;
    if (given.contains("--source")) {
        const auto file = imlui::tools::readFile(given["--source"]);
        if (!file) return failed("no source");
        const auto numbers = imlui::tools::publicNumbers({reinterpret_cast<const char*>(file->data()), file->size()});
        if (!numbers) return refusedByRule(numbers.error());
        if (!numbers->empty()) forms += '\n';
        for (const auto& [name, value] : *numbers)
            forms += std::format("inline constexpr float {} = {}F;\n", name, value);
    }
    if (given.contains("--spirv")) {
        std::vector<std::uint32_t> words = spirvOf(given["--spirv"]);
        if (words.empty()) return failed("no SPIR-V");
        words = imlui::tools::withoutNames(words);
        forms += '\n' + arrayOf("spirv", std::as_bytes(std::span{words}));
        if (given.contains("--glsl")) {
            const imlui::tools::PictureGlsl glsl = imlui::tools::pictureGlsl(std::move(words));
            forms += '\n' + arrayOf("glsl", std::as_bytes(std::span{glsl.text}));
            forms += std::format("\ninline constexpr int textures = {};\n", glsl.textures);
            // The fronts of imlui.platform.opengl_shader_pictures.
            if (!writeText(given["--glsl"] / "330.frag", "#version 330\n" + glsl.text) ||
                !writeText(given["--glsl"] / "300.frag",
                           "#version 300 es\nprecision highp float;\nprecision highp sampler2D;\n" + glsl.text))
                return 1;
        }
    }
    if (given.contains("--dxil")) {
        const auto file = imlui::tools::readFile(given["--dxil"]);
        if (!file) return failed("no DXIL");
        if (const auto fine = imlui::tools::checkDxilPlaces(*file); !fine) return refusedByRule(fine.error());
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
