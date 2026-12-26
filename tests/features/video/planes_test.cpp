// Tests for a video's frames kept with their planes, for a shader (imlui.features.video.planes, .queue, .presenter),
// without a GPU: what is kept of each layout, when the producer converts instead, what is shown when the renderer
// refuses, goes and comes back (imlui.test.fake_shader). shader_test.cpp has the real renderers.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.features.video.color;
import imlui.features.video.convert;
import imlui.features.video.frame;
import imlui.features.video.planes;
import imlui.features.video.presenter;
import imlui.features.video.queue;
import imlui.image.shader_picture;
import imlui.runtime.main_thread;
import imlui.runtime.frame_request;
import imlui.test.fake_shader;
import imlui.testing.headless_frame;
import imlui.testing.rasterizer;

using namespace imlui::video;
using imlui::test::FakeShaderPictures;
using Push = FrameQueue::Push;

namespace {

/// A frame of `layout` with rows longer than they need be, its bytes each another one.
struct PaddedFrame {
    std::array<std::vector<std::uint8_t>, 3> memory;
    Frame frame;
};
PaddedFrame paddedFrame(PixelLayout layout, int width, int height, int bits) {
    PaddedFrame made;
    made.frame = {.width = width, .height = height, .layout = layout, .bits = bits};
    const auto formats = planeFormats(layout, width, height, bits);
    for (std::size_t i = 0; i < formats.size(); ++i) {
        const std::size_t stride = formats[i].rowBytes() + 6;
        made.memory[i].resize(stride * static_cast<std::size_t>(formats[i].height));
        for (std::size_t at = 0; at < made.memory[i].size(); ++at)
            made.memory[i][at] = static_cast<std::uint8_t>(at * 7 + i * 50);
        for (std::size_t at = 1; bits > 8 && at < made.memory[i].size(); at += 2) // no more bits than it says
            made.memory[i][at] = static_cast<std::uint8_t>(made.memory[i][at] & ((1 << (bits - 8)) - 1));
        made.frame.planes[i] = {.data = made.memory[i].data(), .stride = static_cast<std::ptrdiff_t>(stride)};
    }
    return made;
}

std::vector<std::uint8_t> toRgba(const Frame& frame) {
    std::vector<std::uint8_t> rgba(rgbaBytes(frame.width, frame.height));
    EXPECT_TRUE(convertToRgba(frame, rgba));
    return rgba;
}

/// A presenter in frames that render it.
struct PlanesStage {
    imlui::testing::RasterImage shot;
    std::function<void()> tree;
    imlui::testing::HeadlessFrame h{imlui::testing::HeadlessFrame::Options{
        .width = 60,
        .height = 40,
        .textureBackend = true,
        .keepTextures = true,
        .afterTree =
            [this] {
                if (tree) tree();
            },
        .afterRender = [this] { shot = imlui::testing::rasterize(*ImGui::GetDrawData(), h.textures()); }}};
    std::shared_ptr<FrameQueue> queue = std::make_shared<FrameQueue>();
    std::unique_ptr<FakeShaderPictures> renderer = std::make_unique<FakeShaderPictures>();
    FramePresenter presenter{queue};
    double now = 0;

    PlanesStage() {
        tree = [this] {
            (void)presenter.present(now, false);
            if (!presenter.shown()) return;
            ImGui::GetForegroundDrawList()->AddImage(presenter.image(), {0, 0}, {8, 6});
        };
    }
    ~PlanesStage() {
        imlui::runPosted();
        imlui::clearFrameRequests();
    }
    PlanesStage(const PlanesStage&) = delete;
    PlanesStage& operator=(const PlanesStage&) = delete;

    /// A gray frame at `time`, as a decoder's thread gives it, and the red on screen after it.
    int show(std::uint8_t luma, double time) {
        std::vector<std::uint8_t> memory(8 * 6 * 3 / 2, 128);
        std::fill_n(memory.begin(), 8 * 6, luma);
        const Frame frame{.time = time,
                          .width = 8,
                          .height = 6,
                          .planes = {{{.data = memory.data(), .stride = 8}, {.data = memory.data() + 48, .stride = 8}}},
                          .color = {.fullRange = true}};
        EXPECT_EQ(queue->pushConverted(frame, queue->generation(), true), Push::Queued);
        now = time;
        return red();
    }
    int red() {
        h.renderFrame("nothing");
        return shot.rgba[0];
    }
};

} // namespace

TEST(VideoPlanes, KeepWhatIsThere) {
    for (const PixelLayout layout : {PixelLayout::Nv12, PixelLayout::I420, PixelLayout::I422, PixelLayout::I444})
        for (const int bits : {8, 10, 16})
            for (const auto [width, height] : {std::pair{8, 6}, std::pair{7, 5}, std::pair{1, 1}}) {
                SCOPED_TRACE(
                    std::format("layout {}, {} bits, {} x {}", std::to_underlying(layout), bits, width, height));
                const PaddedFrame made = paddedFrame(layout, width, height, bits);
                StoredFrame stored{.width = width, .height = height, .layout = layout, .bits = bits};
                stored.pixels.resize(planeBytes(made.frame));
                ASSERT_TRUE(copyPlanes(made.frame, stored.pixels));
                EXPECT_EQ(toRgba(planesOf(stored)), toRgba(made.frame));
                EXPECT_FALSE(copyPlanes(made.frame, std::span{stored.pixels}.first(stored.pixels.size() - 1)));
                Frame broken = made.frame;
                broken.planes[1].data = nullptr;
                EXPECT_FALSE(copyPlanes(broken, stored.pixels));
            }
    for (const PixelLayout layout : {PixelLayout::Yuy2, PixelLayout::Bgra, PixelLayout::Rgba})
        EXPECT_EQ(planeBytes({.width = 4, .height = 4, .layout = layout}), 0U);
    EXPECT_EQ(planeBytes({.width = 0, .height = 4}), 0U);
}

TEST(VideoPlanes, AreQueuedForWhoTakesThem) {
    FrameQueue queue;
    const PaddedFrame made = paddedFrame(PixelLayout::Nv12, 8, 6, 16);
    const auto queued = [&](bool planes) {
        EXPECT_EQ(queue.pushConverted(made.frame, 1, planes), Push::Queued);
        return std::get<StoredFrame>(queue.takeNext().value_or(StoredFrame{}));
    };
    EXPECT_EQ(queued(true).layout, PixelLayout::Rgba) << "nobody said it takes them";
    queue.setTakesPlanes(true);
    EXPECT_EQ(queued(false).layout, PixelLayout::Rgba) << "its producer wants them converted";
    const StoredFrame stored = queued(true);
    EXPECT_EQ(stored.layout, PixelLayout::Nv12);
    EXPECT_EQ(stored.bits, 16);
    EXPECT_EQ(stored.pixels.size(), 8U * 6 * 2 * 3 / 2);
    imlui::runPosted();
}

TEST(VideoPlanes, AreShownByTheShader) {
    PlanesStage s;
    EXPECT_EQ(s.show(90, 0), 90);
    ASSERT_NE(s.presenter.shader(), nullptr);
    EXPECT_NE(s.presenter.planes(), nullptr);
    EXPECT_EQ(s.presenter.texture().width(), 0);
    EXPECT_EQ(s.show(120, 1), 120);
    EXPECT_EQ(s.renderer->counts->made, 1) << "the same one for every frame";
    EXPECT_EQ(s.renderer->counts->updates, 2);
    EXPECT_EQ(s.queue->bytes(), 8U * 6 * 3 / 2) << "the first one's buffer, for the next";
}

// A renderer that can't: every frame is there all the same, and the producer converts from then on.
TEST(VideoPlanes, AreConvertedWhereTheRendererCant) {
    for (const bool toMake : {true, false}) {
        SCOPED_TRACE(toMake);
        PlanesStage s;
        (toMake ? s.renderer->counts->refusesToMake : s.renderer->counts->refusesPixels) = true;
        EXPECT_EQ(s.show(90, 0), 90);
        EXPECT_EQ(s.presenter.shader(), nullptr);
        EXPECT_EQ(s.presenter.error(), "");
        const int made = s.renderer->counts->made;
        s.renderer->counts->refusesToMake = s.renderer->counts->refusesPixels = false;
        EXPECT_EQ(s.show(120, 1), 120);
        EXPECT_EQ(s.presenter.shader(), nullptr);
        EXPECT_EQ(s.renderer->counts->made, made) << "it isn't asked for each frame again";
        // Another one may.
        s.renderer.reset();
        s.renderer = std::make_unique<FakeShaderPictures>();
        (void)s.red(); // the presenter sees it
        EXPECT_EQ(s.show(150, 2), 150);
        EXPECT_NE(s.presenter.shader(), nullptr);
    }
}

// The device is lost while the video is paused: no frame comes, and the picture stays.
TEST(VideoPlanes, StayWhenTheRendererGoes) {
    PlanesStage s;
    EXPECT_EQ(s.show(90, 0), 90);
    s.renderer.reset();
    s.renderer = std::make_unique<FakeShaderPictures>();
    EXPECT_EQ(s.red(), 90);
    EXPECT_NE(s.presenter.shader(), nullptr);
    EXPECT_EQ(s.renderer->counts->made, 1);
    s.renderer.reset();
    EXPECT_EQ(s.red(), 90);
    EXPECT_EQ(s.presenter.shader(), nullptr);
    EXPECT_EQ(s.show(120, 1), 120);
}

// Too large for the device: the message is the texture's, and the frame before stays.
TEST(VideoPlanes, NoLargerThanTheDeviceTakes) {
    PlanesStage s;
    s.presenter.setMaxTextureSize(2050);
    EXPECT_EQ(s.show(90, 0), 90);
    const PaddedFrame wide = paddedFrame(PixelLayout::Nv12, 2052, 2, 8);
    ASSERT_EQ(s.queue->pushConverted(wide.frame, 1, true), Push::Queued);
    EXPECT_EQ(s.red(), 90);
    EXPECT_NE(s.presenter.error(), "");
    EXPECT_NE(s.presenter.shader(), nullptr);
}

// A half float's own value, for each sample: exact where a video has them, 8 to 11 bits, low or high in the two bytes.
TEST(VideoPlanes, HalfFloatsKeepTheirSamples) {
    std::vector<std::uint16_t> samples(65536);
    std::ranges::iota(samples, std::uint16_t{0});
    std::vector<std::uint16_t> halves(samples.size());
    const auto bytes = [](std::vector<std::uint16_t>& of) {
        return std::span{reinterpret_cast<std::uint8_t*>(of.data()), of.size() * sizeof(std::uint16_t)};
    };
    imlui::toHalfFloats(bytes(samples), bytes(halves));
    for (const std::uint16_t sample : samples) {
        const int half = halves[sample];
        const int exponent = half >> 10;
        const double value = exponent == 0 ? std::ldexp(half, -24) : std::ldexp(1024 + (half & 1023), exponent - 25);
        const double wanted = sample / 65536.0;
        if (std::bit_width(sample) - std::countr_zero(sample) <= 11)
            ASSERT_EQ(value, wanted) << sample;
        else
            ASSERT_NEAR(value, wanted, wanted / 2048) << sample;
    }
}

// Its compiled forms come out of their frames, and what is no frame gives nothing.
TEST(VideoPlanes, TheShaderHasItsForms) {
    const auto startsWith = [](std::span<const std::uint8_t> form, std::string_view start) {
        const std::vector<std::uint8_t> code = imlui::shaderCode(form);
        return code.size() > start.size() && std::ranges::equal(start, code | std::views::take(start.size()), {}, {},
                                                                [](std::uint8_t b) { return static_cast<char>(b); });
    };
    EXPECT_TRUE(startsWith(pictureShader.spirv, std::string_view{"\x03\x02\x23\x07", 4}));
    EXPECT_TRUE(startsWith(pictureShader.glsl, "uniform "));
#if defined(_WIN32)
    EXPECT_TRUE(startsWith(pictureShader.dxil, "DXBC")) << "the container's name, DXIL's too";
    EXPECT_TRUE(startsWith(pictureShader.dxilVertices, "DXBC"));
#endif
    EXPECT_TRUE(imlui::shaderCode({}).empty());
    EXPECT_TRUE(imlui::shaderCode(pictureShader.spirv.first(20)).empty());
}
