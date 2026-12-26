// The rules of docs/development.md, "Writing a shader", that a compiled shader shows: imlui_shader_pack
// (tools/shaders/) refuses what breaks one. They are about what compiles and then goes wrong on one renderer alone, or
// fails with words that don't say why. SPIR-V and DXIL are read here as far as that takes, so the tests need no shader
// compiler.
export module imlui.tools.shader_rules;

import std;

export namespace imlui::tools {

/// A picture's fragment shader as SPIR-V, still with its names: only what every form has, the planes and `Pixel` of
/// shader_picture, one block of constants in rows of four floats. The reason, with what to do, where it isn't so.
[[nodiscard]] std::expected<void, std::string> checkPictureSpirv(std::span<const std::uint32_t> spirv);

/// The registers of a shader as DXIL, a picture's or its vertices', are where SDL_GPU binds: the SPIR-V doesn't tell,
/// as Slang takes them from `register` and the SPIR-V's from `[[vk::binding]]`.
[[nodiscard]] std::expected<void, std::string> checkDxilPlaces(std::span<const std::byte> dxil);

/// A `public static const float` of a shader's source, which its module gets too: the C++ that fills the constants
/// has the names and numbers of their modes from there.
struct PublicNumber {
    std::string name;
    std::string value; ///< as written: "2.0"
    bool operator==(const PublicNumber&) const = default;
};
/// In the source's order. The reason when a public constant is something else.
[[nodiscard]] std::expected<std::vector<PublicNumber>, std::string> publicNumbers(std::string_view source);

} // namespace imlui::tools

module :private;

namespace imlui::tools {

namespace {

using RuleResult = std::expected<void, std::string>;

template <class... Args>
std::unexpected<std::string> refused(std::format_string<Args...> why, Args&&... args) {
    return std::unexpected{std::format(why, std::forward<Args>(args)...)};
}

// ---- SPIR-V: the numbers of its specification (what spirv.hpp has, which comes with SPIRV-Cross)

constexpr std::size_t spirvHeader = 5; ///< words

enum class SpirvOp : std::uint32_t {
    Name = 5,
    MemberName = 6,
    Capability = 17,
    TypeFloat = 22,
    TypeVector = 23,
    TypeImage = 25,
    TypeSampledImage = 27,
    TypeArray = 28,
    TypeStruct = 30,
    TypePointer = 32,
    Constant = 43,
    Variable = 59,
    Decorate = 71,
    MemberDecorate = 72,
    ImageFetch = 95,
};
enum class SpirvCapability : std::uint32_t {
    Matrix = 0,
    Shader = 1,
    Float16 = 9,
    Float64 = 10,
    Int64 = 11,
    Int16 = 22,
    Int8 = 39,
    MinLod = 42,
    ImageQuery = 50,
    DerivativeControl = 51,
};
enum class SpirvDecoration : std::uint32_t {
    Block = 2,
    BuiltIn = 11,
    Location = 30,
    Binding = 33,
    DescriptorSet = 34,
    Offset = 35,
};
enum class SpirvStorage : std::uint32_t {
    UniformConstant = 0,
    Input = 1,
    Uniform = 2,
    Output = 3,
    Private = 6,
    Function = 7,
};

constexpr std::uint32_t planesSet = 2;
constexpr std::uint32_t constantsSet = 3;
constexpr std::uint32_t planePlaces = 3; ///< ShaderPicture::mostPlanes
constexpr std::uint32_t floatBytes = 4;
constexpr std::uint32_t rowBytes = 16;
constexpr std::uint32_t constantRows = 4; ///< ShaderPicture::mostConstants

/// An instruction's words after the first; 0 for one it doesn't have.
struct SpirvWords {
    std::span<const std::uint32_t> words;
    std::uint32_t operator[](std::size_t i) const { return i < words.size() ? words[i] : 0; }
};

std::string spirvText(std::span<const std::uint32_t> words) {
    std::string text;
    for (const std::uint32_t word : words)
        for (int shift = 0; shift < 32; shift += 8) {
            const char c = static_cast<char>(word >> shift & 0xFF);
            if (c == '\0') return text;
            text += c;
        }
    return text;
}

/// What the rules ask of a SPIR-V module.
struct SpirvModule {
    explicit SpirvModule(std::span<const std::uint32_t> spirv);

    struct Type {
        SpirvOp op;
        SpirvWords words; ///< after its own ID
    };
    struct Variable {
        std::uint32_t id;
        std::uint32_t type; ///< what its pointer points to
        SpirvStorage storage;
    };

    [[nodiscard]] std::optional<std::uint32_t> decoration(std::uint32_t id, SpirvDecoration which) const {
        const auto it = decorations.find({id, which});
        return it == decorations.end() ? std::nullopt : std::optional{it->second};
    }
    [[nodiscard]] const Type* type(std::uint32_t id) const {
        const auto it = types.find(id);
        return it == types.end() ? nullptr : &it->second;
    }
    [[nodiscard]] std::string name(std::uint32_t id) const {
        const auto it = names.find(id);
        return it == names.end() ? "?" : it->second;
    }

    std::vector<SpirvCapability> capabilities;
    std::map<std::uint32_t, std::string> names;
    std::map<std::pair<std::uint32_t, std::uint32_t>, std::string> memberNames;
    std::map<std::pair<std::uint32_t, SpirvDecoration>, std::uint32_t> decorations;
    std::map<std::pair<std::uint32_t, std::uint32_t>, std::uint32_t> memberOffsets;
    std::map<std::uint32_t, Type> types;
    std::map<std::uint32_t, std::uint32_t> constants;
    std::vector<Variable> variables;
    bool fetches = false;
};

SpirvModule::SpirvModule(std::span<const std::uint32_t> spirv) {
    for (std::size_t at = spirvHeader; at < spirv.size();) {
        const std::size_t size = std::clamp<std::size_t>(spirv[at] >> 16, 1, spirv.size() - at);
        const SpirvWords words{spirv.subspan(at + 1, size - 1)};
        const auto op = static_cast<SpirvOp>(spirv[at] & 0xFFFF);
        at += size;
        const auto after = [&](std::size_t n) { return words.words.subspan(std::min(n, words.words.size())); };
        switch (op) {
        case SpirvOp::Name: names[words[0]] = spirvText(after(1)); break;
        case SpirvOp::MemberName: memberNames[{words[0], words[1]}] = spirvText(after(2)); break;
        case SpirvOp::Capability: capabilities.push_back(static_cast<SpirvCapability>(words[0])); break;
        case SpirvOp::TypeFloat:
        case SpirvOp::TypeVector:
        case SpirvOp::TypeImage:
        case SpirvOp::TypeSampledImage:
        case SpirvOp::TypeArray:
        case SpirvOp::TypeStruct:
        case SpirvOp::TypePointer: types.insert_or_assign(words[0], Type{.op = op, .words = {after(1)}}); break;
        case SpirvOp::Constant: constants[words[1]] = words[2]; break;
        case SpirvOp::Variable: {
            const Type* const pointer = type(words[0]);
            variables.push_back({.id = words[1],
                                 .type = pointer ? pointer->words[1] : 0,
                                 .storage = static_cast<SpirvStorage>(words[2])});
            break;
        }
        case SpirvOp::Decorate: decorations[{words[0], static_cast<SpirvDecoration>(words[1])}] = words[2]; break;
        case SpirvOp::MemberDecorate:
            if (static_cast<SpirvDecoration>(words[2]) == SpirvDecoration::Offset)
                memberOffsets[{words[0], words[1]}] = words[3];
            break;
        case SpirvOp::ImageFetch: fetches = true; break;
        default: break;
        }
    }
}

RuleResult checkInstructions(const SpirvModule& module) {
    if (module.fetches) return refused("Load() doesn't compile for Direct3D 12 on a plane: take it with Sample()");
    for (const SpirvCapability capability : module.capabilities) {
        switch (capability) {
        case SpirvCapability::Matrix:
        case SpirvCapability::Shader: break;
        case SpirvCapability::Float16:
        case SpirvCapability::Float64:
        case SpirvCapability::Int64:
        case SpirvCapability::Int16:
        case SpirvCapability::Int8:
            return refused(
                "half, double and integers of 8, 16 or 64 bits aren't on every GPU: float, int and uint are");
        case SpirvCapability::MinLod:
            return refused("Sample() with an offset isn't on every GPU as Slang writes it: add the offset to the uv");
        case SpirvCapability::ImageQuery:
            return refused("GetDimensions() doesn't compile for Direct3D 12 on a plane: hand its size over as a "
                           "constant");
        case SpirvCapability::DerivativeControl:
            return refused("OpenGL 3.3 has no fine and coarse derivatives: ddx(), ddy() and fwidth() it has");
        default:
            return refused("it needs the SPIR-V capability {}, which not every GPU has",
                           std::to_underlying(capability));
        }
    }
    return {};
}

/// A plane as shader_picture declares it: a 2D texture of floats with its sampler.
bool isPlaneType(const SpirvModule& module, std::uint32_t id) {
    const SpirvModule::Type* const sampled = module.type(id);
    if (!sampled || sampled->op != SpirvOp::TypeSampledImage) return false;
    const SpirvModule::Type* const image = module.type(sampled->words[0]);
    if (!image || image->op != SpirvOp::TypeImage) return false;
    const SpirvModule::Type* const texel = module.type(image->words[0]);
    constexpr std::uint32_t twoSides = 1;
    // After the sides: for depths, an array, of several samples.
    return texel && texel->op == SpirvOp::TypeFloat && image->words[1] == twoSides && image->words[2] != 1 &&
           image->words[3] == 0 && image->words[4] == 0;
}

/// The bytes of a constant that every form lays out alike; 0 for one of another type.
std::uint32_t constantBytes(const SpirvModule& module, std::uint32_t id) {
    const SpirvModule::Type* const type = module.type(id);
    if (!type) return 0;
    switch (type->op) {
    case SpirvOp::TypeFloat: return type->words[0] == 8 * floatBytes ? floatBytes : 0;
    case SpirvOp::TypeVector: return constantBytes(module, type->words[0]) * type->words[1];
    case SpirvOp::TypeArray: { // each element has a row of its own
        const auto length = module.constants.find(type->words[1]);
        const bool ofRows = constantBytes(module, type->words[0]) == rowBytes;
        return ofRows && length != module.constants.end() ? rowBytes * length->second : 0;
    }
    case SpirvOp::TypeStruct: { // Slang has an array in one of its own
        const SpirvModule::Type* const only = type->words.words.size() == 1 ? module.type(type->words[0]) : nullptr;
        return only && only->op == SpirvOp::TypeArray ? constantBytes(module, type->words[0]) : 0;
    }
    default: return 0;
    }
}

RuleResult checkConstants(const SpirvModule& module, const SpirvModule::Variable& block) {
    const SpirvModule::Type* const type = module.type(block.type);
    if (!type || type->op != SpirvOp::TypeStruct || !module.decoration(block.type, SpirvDecoration::Block))
        return refused("`{}` is a buffer: a picture's shader has its planes and one block of constants",
                       module.name(block.id));
    std::uint32_t end = 0;
    for (std::uint32_t i = 0; i < type->words.words.size(); ++i) {
        const auto named = module.memberNames.find({block.type, i});
        const std::string name = named == module.memberNames.end() ? std::format("number {}", i) : named->second;
        const std::uint32_t bytes = constantBytes(module, type->words[i]);
        if (bytes == 0)
            return refused("the constant `{}` is neither a float, float2, float3 or float4 nor an array of float4: a "
                           "switch is a float, 0 or 1, and a matrix its rows",
                           name);
        const auto offset = module.memberOffsets.find({block.type, i});
        if (offset == module.memberOffsets.end() || offset->second != end)
            return refused("the constant `{}` leaves a gap before it, which Direct3D 12 has elsewhere: in each row of "
                           "four floats, a float2 starts at the first or the third, a float3 or a float4 at the first; "
                           "fill the row before with floats",
                           name);
        end += bytes;
    }
    constexpr std::uint32_t most = constantRows * rowBytes;
    if (end > most)
        return refused("{} floats of constants: {} are the most (ShaderPicture::mostConstants rows of four)",
                       end / floatBytes, most / floatBytes);
    return {};
}

} // namespace

std::expected<void, std::string> checkPictureSpirv(std::span<const std::uint32_t> spirv) {
    const SpirvModule module{spirv};
    if (const RuleResult fine = checkInstructions(module); !fine) return fine;
    bool tinted = false;
    bool constants = false;
    for (const SpirvModule::Variable& variable : module.variables) {
        const std::string name = module.name(variable.id);
        const auto location = module.decoration(variable.id, SpirvDecoration::Location);
        const auto set = module.decoration(variable.id, SpirvDecoration::DescriptorSet);
        const std::uint32_t binding = module.decoration(variable.id, SpirvDecoration::Binding).value_or(0);
        switch (variable.storage) {
        case SpirvStorage::Private:
        case SpirvStorage::Function: break;
        case SpirvStorage::Input:
            if (module.decoration(variable.id, SpirvDecoration::BuiltIn))
                return refused(
                    "something like SV_Position: the renderers don't agree on places on the screen (OpenGL's "
                    "y goes up), and pixel.uv says where in the picture a pixel is");
            if (location.value_or(2) > 1)
                return refused("the input `{}` isn't one of shader_picture's Pixel: nothing fills it", name);
            tinted = tinted || location == 0;
            break;
        case SpirvStorage::Output:
            if (location != 0) return refused("main returns a color, float4 : SV_Target, and nothing else");
            break;
        case SpirvStorage::UniformConstant:
            if (set != planesSet || binding >= planePlaces || !isPlaneType(module, variable.type))
                return refused("the texture `{}` is the shader's own: a picture's are plane0 to plane2 of "
                               "shader_picture",
                               name);
            break;
        case SpirvStorage::Uniform: {
            if (constants) return refused("`{}` is a second block of constants: put them into one", name);
            constants = true;
            if (set != constantsSet || binding != 0)
                return refused("`{}` is in set {}, binding {}: a picture's constants are "
                               "[[vk::binding(0, 3)]] cbuffer Constants : register(b0, space3)",
                               name, set.value_or(0), binding);
            if (const RuleResult fine = checkConstants(module, variable); !fine) return fine;
            break;
        }
        default: return refused("`{}`: a picture's shader has its planes and one block of constants", name);
        }
    }
    if (!tinted)
        return refused("pixel.tint isn't used: multiply the result by it, as opacity and the disabled look come with "
                       "it");
    return {};
}

// ---- DXIL

namespace {

std::uint32_t dxilNumber(std::span<const std::byte> bytes, std::size_t at) {
    std::uint32_t value = 0;
    if (at <= bytes.size() && bytes.size() - at >= sizeof value) std::memcpy(&value, bytes.data() + at, sizeof value);
    return value;
}

/// A part of the container by its four letters; empty when it has none.
std::span<const std::byte> dxilPart(std::span<const std::byte> dxil, std::string_view name) {
    constexpr std::size_t countAt = 28; // after "DXBC", a hash, the version and the size
    for (std::size_t i = 0; i < std::min<std::size_t>(dxilNumber(dxil, countAt), 64); ++i) {
        const std::size_t at = dxilNumber(dxil, countAt + 4 + i * 4);
        if (at + 8 > dxil.size()) continue;
        const std::string_view here{reinterpret_cast<const char*>(dxil.data() + at), name.size()};
        if (here == name)
            return dxil.subspan(at + 8, std::min<std::size_t>(dxilNumber(dxil, at + 4), dxil.size() - at - 8));
    }
    return {};
}

} // namespace

std::expected<void, std::string> checkDxilPlaces(std::span<const std::byte> dxil) {
    const std::span<const std::byte> program = dxilPart(dxil, "DXIL");
    const std::span<const std::byte> state = dxilPart(dxil, "PSV0"); // for the pipeline: what it binds is there
    if (program.empty() || state.empty()) return refused("not DXIL");
    const std::uint32_t stage = dxilNumber(program, 0) >> 16;
    constexpr std::uint32_t vertexStage = 1;
    const bool vertices = stage == vertexStage;

    enum class Kind : std::uint32_t { Sampler = 1, Constants = 2, Texture = 3 };
    const std::size_t countAt = 4 + dxilNumber(state, 0);
    const std::uint32_t count = dxilNumber(state, countAt);
    const std::size_t entryBytes = dxilNumber(state, countAt + 4); // there with a count alone
    for (std::uint32_t i = 0; i < count && countAt + 8 + i * entryBytes < state.size(); ++i) {
        const std::size_t at = countAt + 8 + i * entryBytes;
        const auto kind = static_cast<Kind>(dxilNumber(state, at));
        const std::uint32_t space = dxilNumber(state, at + 4);
        const std::uint32_t first = dxilNumber(state, at + 8);
        if (kind == Kind::Constants) {
            const std::uint32_t wanted = vertices ? 1 : constantsSet;
            if (space != wanted || first != 0)
                return refused("the constants are at register(b{}, space{}): Direct3D 12 has them at register(b0, "
                               "space{})",
                               first, space, wanted);
        } else if ((kind != Kind::Sampler && kind != Kind::Texture) || vertices || space != planesSet ||
                   first >= planePlaces) {
            return refused("it binds something at register {}, space{} that no renderer fills: a picture's textures "
                           "are plane0 to plane2 of shader_picture",
                           first, space);
        }
    }
    return {};
}

// ---- the source

std::expected<std::vector<PublicNumber>, std::string> publicNumbers(std::string_view source) {
    static const std::regex number{R"(public static const float ([a-z][A-Za-z0-9]*) = (-?[0-9]+\.[0-9]+);.*)"};
    std::vector<PublicNumber> found;
    for (const auto part : source | std::views::split('\n')) {
        std::string line{std::string_view{part}};
        if (line.ends_with('\r')) line.pop_back();
        if (!line.starts_with("public static const ")) continue;
        std::smatch parts;
        if (!std::regex_match(line, parts, number))
            return refused("`{}`: a public constant goes to the C++ too, so it is a float written as one number (2.0)",
                           line);
        found.push_back({.name = parts[1], .value = parts[2]});
    }
    return found;
}

} // namespace imlui::tools
