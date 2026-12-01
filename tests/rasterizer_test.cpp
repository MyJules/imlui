// imlui.testing.rasterizer (imlui_testing): ImGui's draw data drawn on the CPU for the UI tests' screenshots. Draw
// lists built by hand, checked pixel by pixel: the fill rule (a shared edge draws once), the blend, the clip rect, the
// vertex and index offsets, callbacks skipped, textures (by ImTextureData and by id, bilinear) and the PNG round trip.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.testing.png;
import imlui.testing.rasterizer;

using namespace imlui::testing;

namespace {

using Rgba = std::array<int, 4>;

constexpr ImU32 rgba(unsigned r, unsigned g, unsigned b, unsigned a) { return r | (g << 8) | (b << 16) | (a << 24); }

/// The id under which lookup() serves `white` (a 1x1 opaque white texture), as the font atlas's white pixel serves
/// the shapes.
constexpr ImTextureID whiteId = 1;
constexpr ImTextureID checkerId = 2;
const std::array<std::uint8_t, 4> white{255, 255, 255, 255};
/// 2x2: red, green / blue, white.
const std::array<std::uint8_t, 16> checker{255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 255};

RasterTexture lookup(ImTextureID id) {
    if (id == whiteId) return {.width = 1, .height = 1, .alphaOnly = false, .pixels = white.data()};
    if (id == checkerId) return {.width = 2, .height = 2, .alphaOnly = false, .pixels = checker.data()};
    return {};
}

/// A draw list filled by hand (no ImGui context needed): quads as two triangles each, in commands.
class List {
public:
    List() : m_list{nullptr} {}

    /// A quad from (x0, y0) to (x1, y1), uv 0..1 across it, as two triangles sharing the diagonal.
    void quad(float x0, float y0, float x1, float y1, ImU32 color) {
        const auto base = static_cast<unsigned>(m_list.VtxBuffer.Size) - m_vtxOffset;
        for (const auto& [x, y, u, v] : std::array<std::array<float, 4>, 4>{
                 {{x0, y0, 0, 0}, {x1, y0, 1, 0}, {x1, y1, 1, 1}, {x0, y1, 0, 1}}})
            m_list.VtxBuffer.push_back(ImDrawVert{.pos = {x, y}, .uv = {u, v}, .col = color});
        for (const unsigned i : {0U, 1U, 2U, 0U, 2U, 3U})
            m_list.IdxBuffer.push_back(static_cast<Index>(base + i));
        m_list.CmdBuffer.back().ElemCount += 6;
    }

    /// Starts a command: its clip rect and texture, and whether its vertices start a new range (VtxOffset).
    void command(ImVec4 clip, ImTextureRef texture, bool newVertexRange = false) {
        if (newVertexRange) m_vtxOffset = static_cast<unsigned>(m_list.VtxBuffer.Size);
        ImDrawCmd cmd;
        cmd.ClipRect = clip;
        cmd.TexRef = texture;
        cmd.VtxOffset = m_vtxOffset;
        cmd.IdxOffset = static_cast<unsigned>(m_list.IdxBuffer.Size);
        m_list.CmdBuffer.push_back(cmd);
    }

    void callback() {
        ImDrawCmd cmd;
        cmd.UserCallback = [](const ImDrawList*, const ImDrawCmd*) { std::abort(); }; // never called
        m_list.CmdBuffer.push_back(cmd);
    }

    [[nodiscard]] RasterImage draw(int width, int height) {
        ImDrawData data;
        data.Valid = true;
        data.DisplayPos = {0, 0};
        data.DisplaySize = {static_cast<float>(width), static_cast<float>(height)};
        data.FramebufferScale = {1, 1};
        data.CmdLists.push_back(&m_list);
        RasterImage image = rasterize(data, &lookup);
        data.CmdLists.clear();
        return image;
    }

private:
    using Index = decltype(ImDrawList::IdxBuffer)::value_type;
    ImDrawList m_list;
    unsigned m_vtxOffset = 0;
};

Rgba pixel(const RasterImage& image, int x, int y) {
    const auto at = static_cast<std::size_t>((y * image.width + x) * 4);
    return {image.rgba[at], image.rgba[at + 1], image.rgba[at + 2], image.rgba[at + 3]};
}

/// The pixels of `image`, row by row, each `r,g,b` (alpha always 255) as a string, for one readable comparison.
std::vector<std::string> rows(const RasterImage& image) {
    std::vector<std::string> out;
    for (int y = 0; y < image.height; ++y) {
        std::string row;
        for (int x = 0; x < image.width; ++x) {
            const Rgba p = pixel(image, x, y);
            EXPECT_EQ(p[3], 255);
            row += std::format("{}{},{},{}", x ? " " : "", p[0], p[1], p[2]);
        }
        out.push_back(std::move(row));
    }
    return out;
}

constexpr ImVec4 noClip{0, 0, 1000, 1000};

} // namespace

TEST(RasterizerTest, AQuadCoversThePixelsWhoseCentersItHoldsOnce) {
    List list;
    list.command(noClip, ImTextureRef{whiteId});
    // Half-transparent red: a pixel blended twice (the shared diagonal drawn by both triangles) would be darker.
    list.quad(1, 1, 3, 3, rgba(255, 0, 0, 128));
    const RasterImage image = list.draw(4, 4);
    ASSERT_EQ(image.width, 4);
    ASSERT_EQ(image.height, 4);
    EXPECT_EQ(rows(image), (std::vector<std::string>{
                               "0,0,0 0,0,0 0,0,0 0,0,0",
                               "0,0,0 128,0,0 128,0,0 0,0,0",
                               "0,0,0 128,0,0 128,0,0 0,0,0",
                               "0,0,0 0,0,0 0,0,0 0,0,0",
                           }));
}

TEST(RasterizerTest, EdgesThroughPixelCentersFollowTheTopLeftRule) {
    List list;
    list.command(noClip, ImTextureRef{whiteId});
    // Edges at x = 0.5 and 2.5, y = 0.5 and 2.5, through pixel centers: the left and top ones are in, the others out.
    list.quad(0.5f, 0.5f, 2.5f, 2.5f, rgba(255, 255, 255, 255));
    EXPECT_EQ(rows(list.draw(3, 3)), (std::vector<std::string>{
                                         "255,255,255 255,255,255 0,0,0",
                                         "255,255,255 255,255,255 0,0,0",
                                         "0,0,0 0,0,0 0,0,0",
                                     }));
}

TEST(RasterizerTest, BlendsOverWhatIsDrawnAndInterpolatesColors) {
    List list;
    list.command(noClip, ImTextureRef{whiteId});
    list.quad(0, 0, 2, 1, rgba(0, 0, 255, 255));
    list.quad(0, 0, 2, 1, rgba(255, 0, 0, 64)); // over blue: red * 64/255 + blue * 191/255
    const RasterImage image = list.draw(2, 1);
    EXPECT_EQ(pixel(image, 0, 0), (Rgba{64, 0, 191, 255}));
    EXPECT_EQ(pixel(image, 1, 0), (Rgba{64, 0, 191, 255}));
}

TEST(RasterizerTest, ClipsToTheCommandsClipRect) {
    List list;
    list.command({1, 1, 3, 2}, ImTextureRef{whiteId});
    list.quad(0, 0, 4, 3, rgba(0, 255, 0, 255));
    EXPECT_EQ(rows(list.draw(4, 3)), (std::vector<std::string>{
                                         "0,0,0 0,0,0 0,0,0 0,0,0",
                                         "0,0,0 0,255,0 0,255,0 0,0,0",
                                         "0,0,0 0,0,0 0,0,0 0,0,0",
                                     }));
}

TEST(RasterizerTest, HonorsVertexAndIndexOffsetsAndSkipsCallbacks) {
    List list;
    list.command(noClip, ImTextureRef{whiteId});
    list.quad(0, 0, 1, 1, rgba(255, 0, 0, 255));
    list.callback();
    list.command(noClip, ImTextureRef{whiteId}, true); // its indices count from a later vertex
    list.quad(1, 0, 2, 1, rgba(0, 255, 0, 255));
    EXPECT_EQ(rows(list.draw(3, 1)), (std::vector<std::string>{"255,0,0 0,255,0 0,0,0"}));
}

TEST(RasterizerTest, SamplesTexturesBilinearlyClampedToTheEdge) {
    List list;
    list.command(noClip, ImTextureRef{checkerId});
    list.quad(0, 0, 2, 2, rgba(255, 255, 255, 255)); // one pixel per texel: the texels themselves
    list.quad(2, 0, 6, 4, rgba(255, 255, 255, 255)); // magnified 2x: between the texels, 3/4 and 1/4
    const RasterImage image = list.draw(6, 4);
    EXPECT_EQ(rows(cropImage(image, 0, 0, 2, 2)), (std::vector<std::string>{
                                                      "255,0,0 0,255,0",
                                                      "0,0,255 255,255,255",
                                                  }));
    EXPECT_EQ(rows(cropImage(image, 2, 0, 4, 1)), (std::vector<std::string>{"255,0,0 191,64,0 64,191,0 0,255,0"}));
    // The vertex color modulates the texel.
    List tinted;
    tinted.command(noClip, ImTextureRef{checkerId});
    tinted.quad(0, 0, 2, 2, rgba(128, 255, 255, 255));
    EXPECT_EQ(pixel(tinted.draw(2, 2), 1, 1), (Rgba{128, 255, 255, 255}));
}

TEST(RasterizerTest, ReadsAnImTextureDatasPixelsAndShowsAMissingTexture) {
    std::array<std::uint8_t, 4> pixels{10, 20, 30, 255};
    ImTextureData texture;
    texture.Format = ImTextureFormat_RGBA32;
    texture.Width = 1;
    texture.Height = 1;
    texture.BytesPerPixel = 4;
    texture.Pixels = pixels.data();
    List list;
    list.command(noClip, texture.GetTexRef());
    list.quad(0, 0, 1, 1, rgba(255, 255, 255, 255));
    list.command(noClip, ImTextureRef{ImTextureID{99}}); // nothing knows it: magenta
    list.quad(1, 0, 2, 1, rgba(255, 255, 255, 255));
    const RasterImage image = list.draw(2, 1);
    texture.Pixels = nullptr; // not ImGui's to free
    EXPECT_EQ(rows(image), (std::vector<std::string>{"10,20,30 255,0,255"}));
}

TEST(RasterizerTest, PngRoundTripKeepsTheColors) {
    RasterImage image{.width = 3, .height = 2, .rgba = {}};
    for (int i = 0; i < 6; ++i)
        image.rgba.insert(image.rgba.end(), {static_cast<std::uint8_t>(i * 40), static_cast<std::uint8_t>(255 - i),
                                             static_cast<std::uint8_t>(i), 255});
    const std::vector<std::byte> png = encodePng(image);
    ASSERT_FALSE(png.empty());
    EXPECT_EQ(encodePng(image), png); // the same bytes every time
    std::string error;
    const RasterImage back = decodePng(png, error);
    EXPECT_EQ(error, "");
    EXPECT_EQ(back.width, 3);
    EXPECT_EQ(back.height, 2);
    EXPECT_EQ(back.rgba, image.rgba);
}
