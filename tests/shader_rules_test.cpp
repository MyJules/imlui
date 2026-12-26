// Tests for what imlui_shader_pack refuses (imlui.tools.shader_rules; docs/development.md, "Writing a shader"), on
// SPIR-V and DXIL made here, so they need no shader compiler. tests/shaders/ has the same as sources, for
// imlui_shaders_check.
#include <gtest/gtest.h>

import std;
import imlui.tools.shader_rules;

using imlui::tools::checkDxilPlaces;
using imlui::tools::checkPictureSpirv;
using imlui::tools::PublicNumber;
using imlui::tools::publicNumbers;

namespace {

using Words = std::vector<std::uint32_t>;

/// The types a made shader has, by their IDs.
enum : std::uint32_t {
    Float1 = 1,
    Float2,
    Float3,
    Float4,
    Int,
    Double,
    Three,
    Rows,
    WrappedRows,
    Image,
    Plane,
    Block,
    Matrix
};

/// SPIR-V of a picture's shader that keeps the rules, but for what a test adds.
struct MadeShader {
    struct Constant {
        std::string name;
        std::uint32_t type;
        std::uint32_t offset;
    };
    struct Variable {
        std::string name;
        std::uint32_t type;
        std::uint32_t storage;
        std::vector<std::pair<std::uint32_t, std::uint32_t>> decorations;
    };

    static constexpr std::uint32_t builtIn = 11;
    static constexpr std::uint32_t location = 30;
    static constexpr std::uint32_t binding = 33;
    static constexpr std::uint32_t set = 34;

    std::vector<std::uint32_t> capabilities{1};
    std::vector<Constant> constants{
        {"strength", Float1, 0}, {"gray", Float1, 4}, {"share", Float2, 8}, {"color", Float4, 16}};
    std::uint32_t blockKind = 2; ///< the decoration Block
    std::vector<Variable> variables{{"pixel.tint", Float4, 1, {{location, 0}}},
                                    {"pixel.uv", Float2, 1, {{location, 1}}},
                                    {"result", Float4, 3, {{location, 0}}},
                                    {"plane0", Plane, 0, {{set, 2}, {binding, 0}}},
                                    {"Constants", Block, 2, {{set, 3}, {binding, 0}}}};
    Words body;

    [[nodiscard]] Words words() const {
        Words out{0x07230203, 0x00010000, 0, 1000, 0};
        const auto add = [&out](std::uint32_t op, Words operands, std::string_view name = {}) {
            if (!name.empty()) {
                Words text(name.size() / 4 + 1);
                std::memcpy(text.data(), name.data(), name.size());
                operands.append_range(text);
            }
            out.push_back(static_cast<std::uint32_t>(operands.size() + 1) << 16 | op);
            out.append_range(operands);
        };
        for (const std::uint32_t capability : capabilities)
            add(17, {capability});
        constexpr std::uint32_t firstVariable = 100;
        for (std::uint32_t i = 0; i < variables.size(); ++i) {
            add(5, {firstVariable + i}, variables[i].name);
            for (const auto& [decoration, value] : variables[i].decorations)
                add(71, {firstVariable + i, decoration, value});
        }
        add(71, {Block, blockKind});
        for (std::uint32_t i = 0; i < constants.size(); ++i) {
            add(6, {Block, i}, constants[i].name);
            add(72, {Block, i, 35, constants[i].offset});
        }
        add(22, {Float1, 32});
        add(23, {Float2, Float1, 2});
        add(23, {Float3, Float1, 3});
        add(23, {Float4, Float1, 4});
        add(21, {Int, 32, 1});
        add(22, {Double, 64});
        add(43, {Int, Three, 3});
        add(28, {Rows, Float4, Three});
        add(30, {WrappedRows, Rows}); // as Slang has them
        add(24, {Matrix, Float4, 4});
        add(25, {Image, Float1, 1, 2, 0, 0, 1, 0});
        add(27, {Plane, Image});
        Words members{Block};
        members.append_range(constants | std::views::transform(&Constant::type));
        add(30, members);
        for (std::uint32_t i = 0; i < variables.size(); ++i) {
            const std::uint32_t pointer = 200 + i;
            add(32, {pointer, variables[i].storage, variables[i].type});
            add(59, {pointer, firstVariable + i, variables[i].storage});
        }
        out.append_range(body);
        return out;
    }

    /// Why it is refused; empty when it isn't.
    [[nodiscard]] std::string refusal() const {
        const auto fine = checkPictureSpirv(words());
        return fine ? "" : fine.error();
    }
};

::testing::AssertionResult tells(const std::string& refusal, std::string_view part) {
    if (refusal.contains(part)) return ::testing::AssertionSuccess();
    return ::testing::AssertionFailure() << (refusal.empty() ? "it wasn't refused" : refusal);
}

struct Resource {
    std::uint32_t kind; ///< 1 a sampler, 2 constants, 3 a texture
    std::uint32_t space;
    std::uint32_t first;
};
/// A DXIL container with only the parts the rules read.
std::vector<std::byte> madeDxil(std::uint32_t stage, std::vector<Resource> resources) {
    Words state{8, 0, 0, static_cast<std::uint32_t>(resources.size())};
    if (!resources.empty()) state.push_back(24);
    for (const Resource& r : resources)
        state.append_range(Words{r.kind, r.space, r.first, r.first, 0, 0});
    const Words program{stage << 16 | 0x60, 1};
    constexpr std::uint32_t firstPart = 40;
    const auto secondPart = static_cast<std::uint32_t>(firstPart + 8 + program.size() * 4);
    const auto letters = [](const char (&name)[5]) {
        std::uint32_t word = 0;
        std::memcpy(&word, name, sizeof word);
        return word;
    };
    Words all{letters("DXBC"), 0, 0, 0, 0, 1, 0, 2, firstPart, secondPart};
    all.append_range(Words{letters("DXIL"), static_cast<std::uint32_t>(program.size() * 4)});
    all.append_range(program);
    all.append_range(Words{letters("PSV0"), static_cast<std::uint32_t>(state.size() * 4)});
    all.append_range(state);
    const auto bytes = std::as_bytes(std::span{all});
    return {bytes.begin(), bytes.end()};
}
std::string dxilRefusal(std::uint32_t stage, std::vector<Resource> resources) {
    const auto fine = checkDxilPlaces(madeDxil(stage, std::move(resources)));
    return fine ? "" : fine.error();
}
constexpr std::uint32_t fragment = 0;
constexpr std::uint32_t vertex = 1;

} // namespace

TEST(ShaderRules, AShaderThatKeepsThemIsTaken) {
    MadeShader shader;
    EXPECT_EQ(shader.refusal(), "");
    shader.constants = {{"rows", Rows, 0}, {"color", Float3, 48}, {"strength", Float1, 60}};
    EXPECT_EQ(shader.refusal(), "") << "an array of rows, and all the room there is";
    shader.constants.front().type = WrappedRows;
    EXPECT_EQ(shader.refusal(), "");
    shader.variables.pop_back();
    EXPECT_EQ(shader.refusal(), "") << "without constants";
}

TEST(ShaderRules, ItsInputsAreTheOnesOfShaderPicture) {
    MadeShader shader;
    shader.variables.push_back({"mask", Plane, 0, {{MadeShader::set, 2}, {MadeShader::binding, 3}}});
    EXPECT_TRUE(tells(shader.refusal(), "the texture `mask` is the shader's own"));

    shader = {};
    shader.variables.push_back({"mask", Image, 0, {{MadeShader::set, 2}, {MadeShader::binding, 1}}});
    EXPECT_TRUE(tells(shader.refusal(), "the texture `mask` is the shader's own")) << "no Sampler2D";

    shader = {};
    shader.variables.push_back({"gl_FragCoord", Float4, 1, {{MadeShader::builtIn, 15}}});
    EXPECT_TRUE(tells(shader.refusal(), "something like SV_Position"));

    shader = {};
    shader.variables.push_back({"normal", Float2, 1, {{MadeShader::location, 2}}});
    EXPECT_TRUE(tells(shader.refusal(), "the input `normal` isn't one of shader_picture's Pixel"));

    shader = {};
    shader.variables.push_back({"gl_FragDepth", Float1, 3, {{MadeShader::builtIn, 22}}});
    EXPECT_TRUE(tells(shader.refusal(), "main returns a color"));

    shader = {};
    shader.variables.push_back({"pushed", Block, 9, {}});
    EXPECT_TRUE(tells(shader.refusal(), "`pushed`: a picture's shader has its planes and one block"));
}

TEST(ShaderRules, TheTintIsUsed) {
    MadeShader shader;
    shader.variables.erase(shader.variables.begin());
    EXPECT_TRUE(tells(shader.refusal(), "pixel.tint isn't used"));
}

TEST(ShaderRules, OneBlockOfConstantsAtItsPlace) {
    MadeShader shader;
    shader.variables.back().decorations = {{MadeShader::set, 0}, {MadeShader::binding, 0}};
    EXPECT_TRUE(tells(shader.refusal(), "`Constants` is in set 0, binding 0"));

    shader = {};
    shader.variables.push_back({"More", Block, 2, {{MadeShader::set, 3}, {MadeShader::binding, 1}}});
    EXPECT_TRUE(tells(shader.refusal(), "`More` is a second block of constants"));

    shader = {};
    shader.blockKind = 3; // BufferBlock
    EXPECT_TRUE(tells(shader.refusal(), "`Constants` is a buffer"));
}

// Where Slang has a constant in the SPIR-V (std140) and Direct3D 12 in its own way differs after a gap alone.
TEST(ShaderRules, ConstantsFillTheirRows) {
    MadeShader shader;
    shader.constants = {{"strength", Float1, 0}, {"share", Float2, 8}};
    EXPECT_TRUE(tells(shader.refusal(), "the constant `share` leaves a gap before it"));
    shader.constants = {{"strength", Float1, 0}, {"color", Float3, 16}};
    EXPECT_TRUE(tells(shader.refusal(), "the constant `color` leaves a gap before it"));
    shader.constants = {{"share", Float2, 0}, {"color", Float4, 16}};
    EXPECT_TRUE(tells(shader.refusal(), "the constant `color` leaves a gap before it"));
}

TEST(ShaderRules, ConstantsAreFloats) {
    MadeShader shader;
    for (const std::uint32_t type : {Int, Double, Matrix}) {
        shader.constants = {{"mode", type, 0}};
        EXPECT_TRUE(tells(shader.refusal(), "the constant `mode` is neither a float")) << type;
    }
}

TEST(ShaderRules, FourRowsOfConstantsAreTheMost) {
    MadeShader shader;
    shader.constants = {{"rows", Rows, 0}, {"last", Float4, 48}, {"over", Float1, 64}};
    EXPECT_TRUE(tells(shader.refusal(), "17 floats of constants: 16 are the most"));
}

TEST(ShaderRules, OnlyWhatEveryFormHas) {
    using Refused = std::pair<std::uint32_t, std::string_view>;
    for (const auto& [capability, why] :
         {Refused{9, "half, double and integers"}, Refused{10, "half, double and integers"},
          Refused{11, "half, double and integers"}, Refused{22, "half, double and integers"},
          Refused{39, "half, double and integers"}, Refused{42, "Sample() with an offset"},
          Refused{50, "GetDimensions()"}, Refused{51, "fine and coarse derivatives"}, Refused{5, "capability 5"}}) {
        MadeShader shader;
        shader.capabilities.push_back(capability);
        EXPECT_TRUE(tells(shader.refusal(), why));
    }
    MadeShader shader;
    shader.body = {5U << 16 | 95, Float4, 300, 301, 302};
    EXPECT_TRUE(tells(shader.refusal(), "Load() doesn't compile for Direct3D 12"));
}

TEST(ShaderRules, WhatIsCutOffIsntReadBeyondItsEnd) {
    const Words whole = MadeShader{}.words();
    for (std::size_t size = 0; size < whole.size(); ++size)
        (void)checkPictureSpirv(std::span{whole}.first(size));
    const std::vector<std::byte> dxil = madeDxil(fragment, {{2, 3, 0}, {3, 2, 0}});
    for (std::size_t size = 0; size < dxil.size(); ++size)
        (void)checkDxilPlaces(std::span{dxil}.first(size));
}

TEST(ShaderRules, DxilHasItsRegistersWhereSdlBinds) {
    EXPECT_EQ(dxilRefusal(fragment, {{2, 3, 0}, {1, 2, 0}, {1, 2, 2}, {3, 2, 0}, {3, 2, 2}}), "");
    EXPECT_EQ(dxilRefusal(fragment, {}), "");
    EXPECT_EQ(dxilRefusal(vertex, {{2, 1, 0}}), "");
    EXPECT_TRUE(tells(dxilRefusal(fragment, {{2, 0, 0}}), "at register(b0, space0): Direct3D 12 has them at "
                                                          "register(b0, space3)"));
    EXPECT_TRUE(tells(dxilRefusal(vertex, {{2, 3, 0}}), "register(b0, space1)"));
    EXPECT_TRUE(tells(dxilRefusal(fragment, {{3, 2, 3}}), "register 3, space2 that no renderer fills"));
    EXPECT_TRUE(tells(dxilRefusal(fragment, {{3, 0, 0}}), "register 0, space0 that no renderer fills"));
    EXPECT_TRUE(tells(dxilRefusal(vertex, {{3, 2, 0}}), "no renderer fills"));
    EXPECT_FALSE(checkDxilPlaces({}));
}

TEST(ShaderRules, PublicConstantsAreForTheCppToo) {
    const auto found = publicNumbers("static const float gamma = 2.2;\n"
                                     "public static const float modeGray = 1.0; // of one color\r\n"
                                     "public static const float coldest = -4.5;\n");
    ASSERT_TRUE(found);
    EXPECT_EQ(*found, (std::vector<PublicNumber>{{"modeGray", "1.0"}, {"coldest", "-4.5"}}));
    for (const std::string_view source :
         {"public static const float half = 1.0 / 2.0;", "public static const int modes = 3;",
          "public static const float2 middle = float2(0.5, 0.5);", "public static const float one = 1;"}) {
        const auto refused = publicNumbers(source);
        ASSERT_FALSE(refused) << source;
        EXPECT_TRUE(tells(refused.error(), "a public constant goes to the C++ too"));
    }
}
