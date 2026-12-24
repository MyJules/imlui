// Tests for StreamTexture (imlui.image.stream_texture): frames shown one after another in the rasterizer's output, the
// buffers handed back, one upload a frame, a size change and the release through the renderer, a lost device, and
// nothing left behind.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.image.stream_texture;
import imlui.runtime.frame_request;
import imlui.testing.headless_frame;
import imlui.testing.rasterizer;

using namespace imlui;

namespace {

using StreamRgba = std::array<std::uint8_t, 4>;
using StreamBuffer = std::vector<std::uint8_t>;

StreamBuffer streamFrame(int width, int height, const std::function<StreamRgba(int, int)>& color) {
    StreamBuffer out;
    out.reserve(static_cast<std::size_t>(width * height) * 4);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            out.append_range(color(x, y));
    return out;
}

StreamBuffer flatStreamFrame(int width, int height, StreamRgba color) {
    return streamFrame(width, height, [color](int, int) { return color; });
}

/// Frames that draw `stream` at (0, 0), a texel a pixel, with the harness as the textures' backend; `shot` is the last
/// one's picture.
struct StreamStage {
    StreamTexture stream;
    bool draw = true;
    imlui::testing::RasterImage shot;
    imlui::testing::HeadlessFrame h{imlui::testing::HeadlessFrame::Options{
        .width = 100,
        .height = 80,
        .textureBackend = true,
        .keepTextures = true,
        .afterTree =
            [this] {
                if (!draw || stream.width() == 0) return;
                ImGui::GetForegroundDrawList()->AddImage(
                    stream.texture(), {0, 0},
                    {static_cast<float>(stream.width()), static_cast<float>(stream.height())});
            },
        .afterRender = [this] { shot = imlui::testing::rasterize(*ImGui::GetDrawData(), h.textures()); }}};

    /// A frame like the Engine's: it serves the requests made before it.
    void frame() {
        beginFrameRequests();
        h.renderFrame("nothing");
    }
    /// Hands `pixels` over; the buffer that came back.
    StreamBuffer give(StreamBuffer pixels, int width, int height) {
        auto back = stream.setFrame(std::move(pixels), width, height);
        EXPECT_TRUE(back.has_value()) << back.error();
        return std::move(back).value_or(StreamBuffer{});
    }
    [[nodiscard]] StreamRgba at(int x, int y) const {
        const std::size_t i = static_cast<std::size_t>(y * shot.width + x) * 4;
        return {shot.rgba[i], shot.rgba[i + 1], shot.rgba[i + 2], shot.rgba[i + 3]};
    }
    [[nodiscard]] const ImTextureData& data() const { return *stream.texture()._TexData; }
};

constexpr StreamRgba streamRed{255, 0, 0, 255};
constexpr StreamRgba streamGreen{0, 255, 0, 255};

} // namespace

TEST(StreamTexture, ShowsEachFrame) {
    StreamStage s;
    EXPECT_EQ(s.stream.width(), 0);
    s.frame(); // nothing to draw yet
    (void)s.give(flatStreamFrame(16, 9, streamRed), 16, 9);
    EXPECT_EQ(s.stream.width(), 16);
    EXPECT_EQ(s.stream.height(), 9);
    s.frame();
    EXPECT_EQ(s.at(0, 0), streamRed);
    EXPECT_EQ(s.at(15, 8), streamRed);
    EXPECT_NE(s.at(16, 9), streamRed);

    (void)s.give(flatStreamFrame(16, 9, streamGreen), 16, 9);
    s.frame();
    EXPECT_EQ(s.at(8, 4), streamGreen);

    // Every texel its own.
    const auto pattern = [](int x, int y) {
        return StreamRgba{static_cast<std::uint8_t>(x * 15), static_cast<std::uint8_t>(y * 25), 77, 255};
    };
    (void)s.give(streamFrame(16, 9, pattern), 16, 9);
    s.frame();
    for (int y = 0; y < 9; ++y)
        for (int x = 0; x < 16; ++x)
            EXPECT_EQ(s.at(x, y), pattern(x, y)) << x << ", " << y;
    // Drawn again without a new frame, it stays.
    s.frame();
    EXPECT_EQ(s.at(3, 5), pattern(3, 5));
}

// The buffer handed over is the texture's, and comes back when the next one replaces it: no copy, no allocation.
TEST(StreamTexture, HandsTheBufferBack) {
    StreamStage s;
    StreamBuffer a = flatStreamFrame(8, 8, streamRed);
    StreamBuffer b = flatStreamFrame(8, 8, streamGreen);
    const std::uint8_t* const first = a.data();
    const std::uint8_t* const second = b.data();
    EXPECT_TRUE(s.give(std::move(a), 8, 8).empty());
    EXPECT_EQ(s.data().Pixels, first);
    s.frame();
    a = s.give(std::move(b), 8, 8);
    EXPECT_EQ(a.data(), first);
    EXPECT_EQ(a.size(), 8u * 8 * 4);
    EXPECT_EQ(s.data().Pixels, second);
    s.frame();
    b = s.give(std::move(a), 8, 8);
    EXPECT_EQ(b.data(), second);
}

// One upload of the whole, whether one frame came since the last or several, before a frame began or in it.
TEST(StreamTexture, QueuesOneUploadAFrame) {
    StreamStage s;
    (void)s.give(flatStreamFrame(8, 6, streamRed), 8, 6);
    s.frame();
    const ImTextureID id = s.data().GetTexID();
    for (int i = 0; i < 3; ++i) {
        (void)s.give(flatStreamFrame(8, 6, streamRed), 8, 6);
        (void)s.give(flatStreamFrame(8, 6, streamGreen), 8, 6);
        ASSERT_EQ(s.data().Status, ImTextureStatus_WantUpdates);
        ASSERT_EQ(s.data().Updates.Size, 1);
        EXPECT_EQ(s.data().Updates[0].w, 8);
        EXPECT_EQ(s.data().Updates[0].h, 6);
        s.frame();
        EXPECT_EQ(s.data().Status, ImTextureStatus_OK);
        EXPECT_EQ(s.at(4, 4), streamGreen);
    }
    EXPECT_EQ(s.data().GetTexID(), id) << "the same texture throughout";
}

// Another size is another texture; the old one goes through the renderer, after the frame that may still draw it.
TEST(StreamTexture, AnotherSizeIsAnotherTexture) {
    StreamStage s;
    (void)s.give(flatStreamFrame(8, 8, streamRed), 8, 8);
    s.frame();
    const ImTextureID id = s.data().GetTexID();
    EXPECT_TRUE(s.give(flatStreamFrame(20, 10, streamGreen), 20, 10).empty());
    EXPECT_EQ(StreamTexture::retiredCount(), 1u);
    s.frame();
    EXPECT_NE(s.data().GetTexID(), id);
    EXPECT_EQ(s.at(19, 9), streamGreen);
    s.frame();
    EXPECT_EQ(StreamTexture::retiredCount(), 0u);
}

// The release asks for the frames it takes, and no more; the stream may be gone meanwhile.
TEST(StreamTexture, ReleaseFinishesWithoutTheStream) {
    StreamStage s;
    s.frame();
    const int before = ImGui::GetPlatformIO().Textures.Size;
    {
        StreamTexture stream;
        ASSERT_TRUE(stream.setFrame(flatStreamFrame(8, 8, streamRed), 8, 8).has_value());
        s.frame();
        EXPECT_EQ(ImGui::GetPlatformIO().Textures.Size, before + 1);
        clearFrameRequests();
    }
    EXPECT_EQ(StreamTexture::retiredCount(), 1u);
    int frames = 0;
    while (frameRequested() && frames < 10) {
        s.frame();
        ++frames;
    }
    EXPECT_EQ(frames, 2);
    EXPECT_EQ(StreamTexture::retiredCount(), 0u);
    EXPECT_EQ(ImGui::GetPlatformIO().Textures.Size, before);
}

TEST(StreamTexture, NothingPilesUp) {
    StreamStage s;
    s.frame();
    const int before = ImGui::GetPlatformIO().Textures.Size;
    for (int i = 0; i < 100; ++i) {
        // A stream a cycle, with a size change, some never drawn.
        StreamTexture stream;
        ASSERT_TRUE(stream.setFrame(flatStreamFrame(8, 8, streamRed), 8, 8).has_value());
        if (i % 2 == 0) s.frame();
        ASSERT_TRUE(stream.setFrame(flatStreamFrame(9, 8, streamRed), 9, 8).has_value());
        if (i % 3 == 0) s.frame();
        s.stream = std::move(stream);
        EXPECT_LE(StreamTexture::retiredCount(), 8u);
    }
    s.stream.clear();
    EXPECT_EQ(s.stream.width(), 0);
    for (int i = 0; i < 3; ++i)
        s.frame();
    EXPECT_EQ(StreamTexture::retiredCount(), 0u);
    EXPECT_EQ(ImGui::GetPlatformIO().Textures.Size, before);
}

// A stream that outlives its ImGui context, and one released right before the context goes (an app that quits).
TEST(StreamTexture, OutlivesItsContext) {
    StreamTexture stream;
    {
        StreamStage s;
        ASSERT_TRUE(stream.setFrame(flatStreamFrame(8, 8, streamRed), 8, 8).has_value());
        (void)s.give(flatStreamFrame(8, 8, streamRed), 8, 8);
        s.frame();
        s.stream.clear();
        EXPECT_EQ(StreamTexture::retiredCount(), 1u);
    }
    EXPECT_EQ(StreamTexture::retiredCount(), 0u);
    // In the next context it starts again.
    StreamStage s;
    ASSERT_TRUE(stream.setFrame(flatStreamFrame(8, 8, streamGreen), 8, 8).has_value());
    EXPECT_EQ(StreamTexture::retiredCount(), 0u);
    s.stream = std::move(stream);
    s.frame();
    EXPECT_EQ(s.at(4, 4), streamGreen);
}

// The renderer destroyed the texture (its device was lost): the frame shown is there to make it again from.
TEST(StreamTexture, ComesBackAfterALostDevice) {
    StreamStage s;
    (void)s.give(flatStreamFrame(8, 8, streamGreen), 8, 8);
    s.frame();
    ImTextureData& texture = *s.stream.texture()._TexData;
    const ImTextureID lost = texture.GetTexID();
    texture.SetTexID(imgui::invalidTextureId);
    texture.SetStatus(ImTextureStatus_Destroyed); // as the backends' shutdown does
    s.frame();
    EXPECT_EQ(texture.Status, ImTextureStatus_OK);
    EXPECT_NE(texture.GetTexID(), lost);
    EXPECT_EQ(s.at(4, 4), streamGreen);
}

TEST(StreamTexture, RefusesWhatItCantShow) {
    StreamStage s;
    (void)s.give(flatStreamFrame(8, 8, streamGreen), 8, 8);
    EXPECT_FALSE(s.stream.setFrame(StreamBuffer(10), 8, 8).has_value());
    EXPECT_FALSE(s.stream.setFrame({}, 0, 0).has_value());
    EXPECT_FALSE(s.stream.setFrame({}, -1, 4).has_value());
    int asked = 0;
    s.stream.setMaxTextureSize([&] {
        ++asked;
        return 4096;
    });
    const auto wide = [](int width) { return StreamBuffer(static_cast<std::size_t>(width) * 4); };
    const auto refused = s.stream.setFrame(wide(4097), 4097, 1);
    ASSERT_FALSE(refused.has_value());
    EXPECT_NE(refused.error().find("at most 4096"), std::string::npos) << refused.error();
    EXPECT_EQ(asked, 1);
    // What was shown still is.
    s.frame();
    EXPECT_EQ(s.at(4, 4), streamGreen);
    (void)s.give(wide(2048), 2048, 1);
    EXPECT_EQ(asked, 1) << "every renderer has 2048";
    (void)s.give(wide(4096), 4096, 1);
    EXPECT_FALSE(s.stream.setFrame(wide(65536), 65536, 1).has_value());
}
