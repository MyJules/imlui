// A renderer's part for pictures through a shader (imlui.image.shader_picture) without a GPU: it shows a video's Y in
// gray, counts what it is asked for, and refuses when the test says so.
export module imlui.test.fake_shader;

import std;

import imgui;
import imlui.image.shader_picture;
import imlui.image.stream_texture;

export namespace imlui::test {

class FakeShaderPictures final : public ShaderPictures {
public:
    struct Counts {
        bool refusesToMake = false;
        bool refusesPixels = false;
        bool there = true; ///< false: the renderer went
        int made = 0;
        int updates = 0;
        int draws = 0; ///< begin()s
    };

    FakeShaderPictures() = default;
    ~FakeShaderPictures() override { counts->there = false; }
    FakeShaderPictures(const FakeShaderPictures&) = delete;
    FakeShaderPictures& operator=(const FakeShaderPictures&) = delete;
    FakeShaderPictures(FakeShaderPictures&&) = delete;
    FakeShaderPictures& operator=(FakeShaderPictures&&) = delete;

    [[nodiscard]] std::unique_ptr<ShaderPicture> make(const PictureShader&,
                                                      std::span<const PlaneFormat> planes) override;

    const std::shared_ptr<Counts> counts = std::make_shared<Counts>(); ///< outlives it
};

} // namespace imlui::test

module :private;

namespace imlui::test {

namespace {

class FakeShaderPicture final : public ShaderPicture {
public:
    FakeShaderPicture(std::shared_ptr<FakeShaderPictures::Counts> counts, PlaneFormat luma)
        : m_counts{std::move(counts)}, m_luma{luma} {}

    [[nodiscard]] bool alive() const override { return m_counts->there; }
    [[nodiscard]] bool update(std::span<const std::uint8_t> pixels) override {
        if (m_counts->refusesPixels) return false;
        ++m_counts->updates;
        std::vector<std::uint8_t> gray;
        const auto step = static_cast<std::size_t>(m_luma.bytes);
        for (std::size_t i = step - 1; i < m_luma.size(); i += step)
            gray.append_range(std::array<std::uint8_t, 4>{pixels[i], pixels[i], pixels[i], 255});
        return m_texture.setFrame(std::move(gray), m_luma.width, m_luma.height).has_value();
    }
    [[nodiscard]] ImTextureRef texture() const override { return m_texture.texture(); }
    void begin(ImDrawList&, const Constants&) const override { ++m_counts->draws; }

private:
    std::shared_ptr<FakeShaderPictures::Counts> m_counts;
    PlaneFormat m_luma;
    StreamTexture m_texture;
};

} // namespace

std::unique_ptr<ShaderPicture> FakeShaderPictures::make(const PictureShader&, std::span<const PlaneFormat> planes) {
    if (counts->refusesToMake) return nullptr;
    ++counts->made;
    return std::make_unique<FakeShaderPicture>(counts, planes.front());
}

} // namespace imlui::test
