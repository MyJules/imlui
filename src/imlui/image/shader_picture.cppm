// ShaderPicture: a picture in planes (a video's Y, U and V) that a shader of its owner's turns into colors while ImGui
// draws it. imlui's only way to a shader that isn't ImGui's, for C++ alone: a renderer that can (SDL_GPU's on Direct3D
// 12 and Vulkan, OpenGL's) makes them, and where there is none (a terminal, a test without a window, Metal, a browser)
// the owner hands RGBA to a StreamTexture instead.
//
// What is drawn stays ImGui's: between begin() and end(), draw commands with texture() take the shader in place of
// ImGui's, so their place in the draw order, clip rects, rounded corners, tint and turned uv work as for any image.
//
// The renderer owns the shader and the textures. They go with its device: alive() is false from then on, and the owner,
// which keeps the pixels, makes another one.
export module imlui.image.shader_picture;

import std;

import imgui;
import imlui.runtime.context_key;
import zstd;

export namespace imlui {

/// A fragment shader in the forms the renderers take, each one zstd frame; an empty one leaves that renderer out. It
/// gets the vertex's tint and uv, up to ShaderPicture::mostPlanes textures (as many as it says) and four-float
/// constants, as shaders/shader_picture.slang declares them; imlui_add_shader (cmake/ImluiShaders.cmake) makes the
/// forms from one source in Slang. It lives as long as the program: the renderers know it by its address.
struct PictureShader {
    std::string_view name;               ///< for messages
    std::span<const std::uint8_t> spirv; ///< Vulkan's
    std::span<const std::uint8_t> dxil;  ///< Direct3D 12's
    /// imlui.image.picture_vertex_code's, with `dxil`: Direct3D 12 takes no pipeline of it and ImGui's DXBC. Here, not
    /// in the renderer, so only a program with such a shader has them.
    std::span<const std::uint8_t> dxilVertices;
    std::span<const std::uint8_t> glsl; ///< OpenGL's, without #version and precision
    int textures = 1;
};
/// The form out of its frame; empty when it isn't one.
[[nodiscard]] std::vector<std::uint8_t> shaderCode(std::span<const std::uint8_t> form);

/// A plane's texture: its size, and what a pixel of it has.
struct PlaneFormat {
    int width = 0;
    int height = 0;
    int channels = 1; ///< 1 or 2
    int bytes = 1;    ///< a channel's: 1, or 2 with the low one first

    [[nodiscard]] constexpr std::size_t rowBytes() const {
        return static_cast<std::size_t>(width) * static_cast<std::size_t>(channels * bytes);
    }
    [[nodiscard]] constexpr std::size_t size() const { return rowBytes() * static_cast<std::size_t>(height); }
};

/// Samples of two bytes as the half floats of their shares of 65536, for a device whose 16-bit textures don't filter or
/// aren't there: exact with 11 bits or fewer, wherever in the two bytes they are, so with a video's 10. `out` is as
/// long as `samples`. Any thread.
void toHalfFloats(std::span<const std::uint8_t> samples, std::span<std::uint8_t> out);

/// Main thread only, with its ImGui context current, as everything below.
class ShaderPicture {
public:
    static constexpr std::size_t mostPlanes = 3;
    static constexpr std::size_t mostConstants = 4;
    using Constants = std::array<std::array<float, 4>, mostConstants>;

    ShaderPicture() = default;
    /// What this frame drew of it is still drawn.
    virtual ~ShaderPicture() = default;
    ShaderPicture(const ShaderPicture&) = delete;
    ShaderPicture& operator=(const ShaderPicture&) = delete;
    ShaderPicture(ShaderPicture&&) = delete;
    ShaderPicture& operator=(ShaderPicture&&) = delete;

    /// Its renderer still has it.
    [[nodiscard]] virtual bool alive() const = 0;
    /// Shows `pixels` from this frame on: the planes one after the other, rows without padding. False (and logged once)
    /// when the device didn't take them.
    [[nodiscard]] virtual bool update(std::span<const std::uint8_t> pixels) = 0;
    /// The first plane, for the draw commands between begin() and end(), and for nothing else.
    [[nodiscard]] virtual ImTextureRef texture() const = 0;
    virtual void begin(ImDrawList& list, const Constants& constants) const = 0;
    static void end(ImDrawList& list);
};

/// What makes them: a renderer's part, which the current ImGui context has from its construction to its destruction.
class ShaderPictures {
public:
    ShaderPictures();
    virtual ~ShaderPictures();
    ShaderPictures(const ShaderPictures&) = delete;
    ShaderPictures& operator=(const ShaderPictures&) = delete;
    ShaderPictures(ShaderPictures&&) = delete;
    ShaderPictures& operator=(ShaderPictures&&) = delete;

    /// Null (and logged) when the renderer can't: the shader has no form for it or doesn't compile, a format or a size
    /// the device has no textures of.
    [[nodiscard]] virtual std::unique_ptr<ShaderPicture> make(const PictureShader& shader,
                                                              std::span<const PlaneFormat> planes) = 0;
};

/// The current ImGui context's; null where its renderer has none.
[[nodiscard]] ShaderPictures* shaderPictures();
/// Counts the renderers that started: another number is another device, so what one couldn't may be tried again.
[[nodiscard]] std::uint64_t shaderPicturesNumber();

} // namespace imlui

module :private;

namespace imlui {

namespace {

struct ContextShaderPictures {
    std::uint64_t context = 0; ///< contextKey()
    ShaderPictures* pictures = nullptr;
};
/// One for each window's context, until its renderer ends.
std::vector<ContextShaderPictures> contextShaderPictures;
std::uint64_t shaderPicturesStarted = 0;

} // namespace

std::vector<std::uint8_t> shaderCode(std::span<const std::uint8_t> form) {
    const auto frame = std::as_bytes(form);
    std::vector<std::uint8_t> code(static_cast<std::size_t>(zstd::contentSize(frame).value_or(0)));
    if (!code.empty() && !zstd::decompress(frame, std::as_writable_bytes(std::span{code}))) code.clear();
    return code;
}

void toHalfFloats(std::span<const std::uint8_t> samples, std::span<std::uint8_t> out) {
    // A float whose exponent is as much smaller as a half's bias is (112) has the half's bits, 13 places further up.
    constexpr float smaller = 0x1p-128F; // 1 / 65536 and 2 to the -112
    constexpr std::uint32_t roundUp = 1U << 12U;
    constexpr unsigned places = 13;
    for (std::size_t i = 0; i + 1 < std::min(samples.size(), out.size()); i += 2) {
        std::uint16_t sample = 0;
        std::memcpy(&sample, samples.data() + i, sizeof sample);
        const auto bits = std::bit_cast<std::uint32_t>(static_cast<float>(sample) * smaller);
        const auto half = static_cast<std::uint16_t>((bits + roundUp) >> places);
        std::memcpy(out.data() + i, &half, sizeof half);
    }
}

void ShaderPicture::end(ImDrawList& list) {
    // Null with a test's renderer, which has no state.
    if (const auto reset = ImGui::GetPlatformIO().DrawCallback_ResetRenderState) list.AddCallback(reset, nullptr);
}

ShaderPictures* shaderPictures() {
    if (contextShaderPictures.empty()) return nullptr;
    const auto it = std::ranges::find(contextShaderPictures, contextKey(), &ContextShaderPictures::context);
    return it == contextShaderPictures.end() ? nullptr : it->pictures;
}

ShaderPictures::ShaderPictures() {
    contextShaderPictures.push_back({.context = contextKey(), .pictures = this});
    ++shaderPicturesStarted;
}

ShaderPictures::~ShaderPictures() {
    std::erase_if(contextShaderPictures, [this](const ContextShaderPictures& c) { return c.pictures == this; });
}

std::uint64_t shaderPicturesNumber() { return shaderPicturesStarted; }

} // namespace imlui