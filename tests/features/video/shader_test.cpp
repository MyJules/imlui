// Tests for a video's picture through the shader (features/video/shaders/picture.slang, imlui.image.shader_picture) on
// each renderer that starts here: the same colors as the converter's on the CPU, of every layout, depth and transfer
// and of real files; ImGui's clip rects, draw order and own shader around it; a lost device. Each opens a hidden
// window and reads its frame back: label `gl`. planes_test.cpp has what needs no GPU. On Linux linux_gpu_test.cpp's
// IMLUI_TEST_GPU_NODE and IMLUI_TEST_GPU_CLIPS go here too.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.features.audio.service;
import imlui.features.video.convert;
import imlui.features.video.decode_threads;
import imlui.features.video.decoder;
import imlui.features.video.decoder_maker;
import imlui.features.video.frame;
import imlui.features.video.picture;
import imlui.features.video.planes;
import imlui.features.video.platform;
import imlui.features.video.playback;
import imlui.features.video.player;
import imlui.features.video.presenter;
import imlui.features.video.queue;
import imlui.image.shader_picture;
import imlui.platform.sdl_window;
import imlui.runtime.main_thread;
#if defined(__linux__) && !defined(__ANDROID__)
import imlui.features.video.linux_gpu;
import imlui.test.linux_ffmpeg;
#endif

using namespace imlui::video;
using imlui::ShaderPicture;
using imlui::platform::FrameCapture;
using imlui::platform::GraphicsApi;
using Rgb = std::array<int, 3>;

namespace {

constexpr int cell = 8;    ///< of the made pictures: pixels of one color
constexpr int across = 20; ///< cells
constexpr int down = 14;

/// A picture of cells, each with colors of its own, in 16 bits a sample: brought to a layout's by madePicture().
struct Cells {
    std::vector<std::uint8_t> bytes;
    Frame frame;
};

/// `width` and `height` may cut the last cells.
Cells madePicture(PixelLayout layout, int bits, ColorSpec color, int width, int height) {
    Cells made;
    made.frame = {.width = width, .height = height, .layout = layout, .bits = bits, .color = color};
    const auto formats = planeFormats(layout, width, height, bits);
    made.bytes.resize(planeBytes(made.frame));
    const ChromaBlock block = chromaBlock(layout);
    // Y from edge to edge of the range and beyond, U and V all around the gray.
    const auto sampleAt = [&](int x, int y, int part) {
        const int i = y / cell * across + x / cell;
        if (part == 0) return i * 255 / (across * down - 1);
        return 128 + (part == 1 ? i * 37 : i * 53) % 121 - 60;
    };
    std::uint8_t* to = made.bytes.data();
    for (std::size_t p = 0; p < formats.size(); ++p) {
        made.frame.planes[p] = {.data = to, .stride = static_cast<std::ptrdiff_t>(formats[p].rowBytes())};
        for (int y = 0; y < formats[p].height; ++y)
            for (int x = 0; x < formats[p].width; ++x)
                for (int c = 0; c < formats[p].channels; ++c) {
                    const int part = static_cast<int>(p) + c;
                    const int value = p == 0 ? sampleAt(x, y, 0) : sampleAt(x * block.across, y * block.down, part);
                    if (formats[p].bytes == 1) {
                        *to++ = static_cast<std::uint8_t>(value);
                    } else {
                        const int wide = value << (bits - 8);
                        *to++ = static_cast<std::uint8_t>(wide & 0xFF);
                        *to++ = static_cast<std::uint8_t>(wide >> 8);
                    }
                }
    }
    return made;
}

Rgb pixelOf(std::span<const std::uint8_t> rgba, int width, int x, int y) {
    const std::size_t at =
        (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)) * 4;
    return {rgba[at], rgba[at + 1], rgba[at + 2]};
}

int farthestChannel(Rgb a, Rgb b) {
    return std::ranges::max(std::views::zip_transform([](int x, int y) { return std::abs(x - y); }, a, b));
}

std::vector<std::uint8_t> onCpu(const Frame& frame) {
    std::vector<std::uint8_t> rgba(rgbaBytes(frame.width, frame.height));
    EXPECT_TRUE(convertToRgba(frame, rgba));
    return rgba;
}

/// A frame with a U and a V for each pixel, between those it has as a linear filter takes them, in 16 bits.
Cells withEveryChroma(const Frame& frame) {
    Cells made;
    made.frame = frame;
    made.frame.layout = PixelLayout::I444;
    made.frame.bits = 16;
    const int step = frame.bits > 8 ? 2 : 1;
    const ChromaBlock block = chromaBlock(frame.layout);
    const auto sampleOf = [&](std::size_t plane, int column, int row) {
        const std::uint8_t* const at = frame.planes[plane].data + frame.planes[plane].stride * row + column * step;
        return (step == 2 ? at[0] | at[1] << 8 : at[0]) << (16 - frame.bits);
    };
    const auto chromaOf = [&](int part, int column, int row) {
        return static_cast<float>(frame.layout == PixelLayout::Nv12
                                      ? sampleOf(1, column * 2 + part, row)
                                      : sampleOf(static_cast<std::size_t>(1 + part), column, row));
    };
    const auto between = [&](int x, int y, int part) {
        const auto sides = [](int at, int pixels, int covered) {
            const int size = (pixels + covered - 1) / covered;
            const float place = std::clamp((static_cast<float>(at) + 0.5F) / static_cast<float>(covered) - 0.5F, 0.0F,
                                           static_cast<float>(size - 1));
            const int first = static_cast<int>(place);
            return std::tuple{first, std::min(first + 1, size - 1), place - static_cast<float>(first)};
        };
        const auto [x0, x1, toRight] = sides(x, frame.width, block.across);
        const auto [y0, y1, toBottom] = sides(y, frame.height, block.down);
        const auto mixed = [&](int row, int from, int to, float share) {
            return std::lerp(chromaOf(part, from, row), chromaOf(part, to, row), share);
        };
        return static_cast<int>(std::lerp(mixed(y0, x0, x1, toRight), mixed(y1, x0, x1, toRight), toBottom) + 0.5F);
    };
    made.bytes.resize(planeBytes(made.frame));
    std::uint8_t* to = made.bytes.data();
    for (int part = -1; part < 2; ++part) {
        made.frame.planes[static_cast<std::size_t>(part + 1)] = {.data = to, .stride = frame.width * 2};
        for (int y = 0; y < frame.height; ++y)
            for (int x = 0; x < frame.width; ++x) {
                const int value = part < 0 ? sampleOf(0, x, y) : between(x, y, part);
                *to++ = static_cast<std::uint8_t>(value & 0xFF);
                *to++ = static_cast<std::uint8_t>(value >> 8);
            }
    }
    return made;
}

MediaSource fileSource(const std::string& name) {
    return {.kind = MediaSource::Kind::File, .name = name, .path = std::filesystem::path{IMLUI_VIDEO_TEST_DATA} / name};
}

/// The decoders made from here on: on the GPU where that works, or in software.
void decodeBy(bool gpu) {
#if defined(__linux__) && !defined(__ANDROID__)
    gpuSeam() = imlui::test::realGpu();
#endif
    setDecoderFactory([gpu](bool) { return platformDecoder({.gpu = gpu}).value(); });
}

std::string_view nameOf(Decoding decoding) {
    switch (decoding) {
    case Decoding::Gpu: return "on the GPU";
    case Decoding::Software: return "in software";
    case Decoding::Unknown: break;
    }
    return "somehow";
}

class VideoShaderTest : public ::testing::TestWithParam<GraphicsApi> {
protected:
    static constexpr float left = 10; ///< where a picture is drawn
    static constexpr float top = 6;

    void SetUp() override {
        // Vulkan has no picture for a hidden window. Shown, it leaves the focus where it is.
        ASSERT_TRUE(m_window.create({.title = "imlui video shader test",
                                     .width = 360,
                                     .height = 260,
                                     .visible = GetParam() == GraphicsApi::Vulkan,
                                     .activate = false}));
        ASSERT_TRUE(m_window.open(GetParam()));
        const auto info = m_window.rendererInfo();
        ASSERT_TRUE(info);
        if (info->api != GetParam()) GTEST_SKIP() << "it doesn't start here";
        m_queue = std::make_shared<FrameQueue>();
        frame({});
        m_presenter = std::make_unique<FramePresenter>(m_queue);
    }
    void TearDown() override {
#if defined(__linux__) && !defined(__ANDROID__)
        gpuSeam() = {};
#endif
        setDecoderFactory({});
        m_presenter.reset();
        imlui::runPosted();
    }

    /// A frame with what `draw` draws, read back.
    FrameCapture frame(const std::function<void(ImDrawList&)>& draw) {
        FrameCapture shot;
        bool taken = false;
        m_window.pollEvents();
        m_window.beginFrame();
        if (m_presenter) (void)m_presenter->present(0, false);
        if (draw) draw(*ImGui::GetForegroundDrawList());
        m_window.captureNextFrame([&](FrameCapture c) {
            shot = std::move(c);
            taken = true;
        });
        m_window.endFrame(0.0F, 0.0F, 1.0F);
        EXPECT_TRUE(taken) << "the frame wasn't captured";
        EXPECT_EQ(shot.error, "");
        return shot;
    }
    void push(const Frame& picture) {
        m_queue->clear();
        m_presenter->showNextAtOnce();
        ASSERT_EQ(m_queue->pushConverted(picture, m_queue->generation(), true), FrameQueue::Push::Queued);
    }
    void picture(ImDrawList& list, float x = left, float y = top) const {
        ASSERT_NE(m_presenter->shader(), nullptr) << "it was converted on the CPU";
        const StoredFrame& planes = *m_presenter->planes();
        m_presenter->shader()->begin(list, m_presenter->constants());
        list.AddImage(m_presenter->image(), {x, y},
                      {x + static_cast<float>(planes.width), y + static_cast<float>(planes.height)});
        ShaderPicture::end(list);
    }

    /// In the middle of each cell, clear of what the filter takes from the next one's U and V.
    void expectLikeTheCpu(const Cells& made, int tolerance) {
        push(made.frame);
        const FrameCapture shot = frame([&](ImDrawList& list) { picture(list); });
        ASSERT_FALSE(shot.rgba.empty());
        const std::vector<std::uint8_t> wanted = onCpu(made.frame);
        int farthest = 0;
        for (int y = cell / 2; y < made.frame.height; y += cell)
            for (int x = cell / 2; x < made.frame.width; x += cell) {
                const Rgb got = pixelOf(shot.rgba, shot.width, x + static_cast<int>(left), y + static_cast<int>(top));
                const Rgb want = pixelOf(wanted, made.frame.width, x, y);
                farthest = std::max(farthest, farthestChannel(got, want));
                ASSERT_LE(farthestChannel(got, want), tolerance)
                    << x << ", " << y << ": " << got[0] << ' ' << got[1] << ' ' << got[2] << " for " << want[0] << ' '
                    << want[1] << ' ' << want[2];
            }
        RecordProperty("farthest", farthest);
    }

    /// The fifth picture of a file, or its last, all over. The shader takes U and V between their samples, which the
    /// CPU doesn't: it is given them made so.
    void expectFileLikeTheCpu(const std::string& name, bool gpu) {
        decodeBy(gpu);
        const auto decoder = platformDecoder({.gpu = gpu}).value();
        const auto info = decoder->open(fileSource(name));
        if (!info) {
            std::println("not looked at: {}", info.error()); // no codec for it here
            return;
        }
        std::optional<Frame> decoded;
        for (int pictures = 0; pictures < 5;) {
            auto item = decoder->next();
#if defined(__linux__) && !defined(__ANDROID__)
            if (!item && imlui::test::isWithoutSoftware(item.error())) {
                std::println("not looked at: {}", item.error());
                return;
            }
#endif
            ASSERT_TRUE(item) << item.error();
            if (std::holds_alternative<MediaEnd>(*item)) break;
            if (auto* f = std::get_if<Frame>(&*item)) {
                decoded = std::move(*f);
                ++pictures;
            }
        }
        ASSERT_TRUE(decoded);
        std::println("{}: {} x {}, layout {}, {} bits, transfer {}, {}", name, decoded->width, decoded->height,
                     std::to_underlying(decoded->layout), decoded->bits, std::to_underlying(decoded->color.transfer),
                     nameOf(decoder->decoding()));
        push(*decoded);
        const FrameCapture shot = frame([&](ImDrawList& list) { picture(list); });
        const std::vector<std::uint8_t> wanted = onCpu(withEveryChroma(*decoded).frame);
        const int width = std::min(decoded->width, shot.width - static_cast<int>(left));
        const int height = std::min(decoded->height, shot.height - static_cast<int>(top));
        int looked = 0;
        int alike = 0;
        int farthest = 0;
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x) {
                const int far = farthestChannel(
                    pixelOf(shot.rgba, shot.width, x + static_cast<int>(left), y + static_cast<int>(top)),
                    pixelOf(wanted, decoded->width, x, y));
                ++looked;
                farthest = std::max(farthest, far);
                if (far <= 2) ++alike; // 2: a renderer in software (Mesa's) filters coarsely
            }
        // A channel that BT.2020's colors nearly cancel out in is steep there: the CPU's tables of 12 bits show.
        EXPECT_GT(alike, looked * 99 / 100) << "the farthest is " << farthest << " apart";
    }

    imlui::platform::SdlWindow m_window;
    std::shared_ptr<FrameQueue> m_queue;
    std::unique_ptr<FramePresenter> m_presenter;
};

constexpr std::array renderers{GraphicsApi::OpenGL, GraphicsApi::Vulkan,
#if defined(_WIN32)
                               GraphicsApi::Direct3D12
#endif
};

constexpr int wholeWidth = across * cell;
constexpr int wholeHeight = down * cell;

} // namespace

TEST_P(VideoShaderTest, SdrIsAsOnTheCpu) {
    for (const ColorMatrix matrix : {ColorMatrix::Bt601, ColorMatrix::Bt709})
        for (const bool fullRange : {false, true})
            for (const int bits : {8, 16}) {
                SCOPED_TRACE(std::format("matrix {}, full {}, {} bits", std::to_underlying(matrix), fullRange, bits));
                expectLikeTheCpu(madePicture(PixelLayout::Nv12, bits, {.matrix = matrix, .fullRange = fullRange},
                                             wholeWidth, wholeHeight),
                                 1);
            }
}

// What a software decoder gives, sizes that aren't even, rows that aren't aligned.
TEST_P(VideoShaderTest, EveryLayoutIsAsOnTheCpu) {
    for (const PixelLayout layout : {PixelLayout::Nv12, PixelLayout::I420, PixelLayout::I422, PixelLayout::I444})
        for (const int bits : {8, 10, 12})
            for (const int less : {0, 1, 3}) {
                SCOPED_TRACE(std::format("layout {}, {} bits, {} less", std::to_underlying(layout), bits, less));
                expectLikeTheCpu(madePicture(layout, bits, {}, wholeWidth - less, wholeHeight - less), 1);
            }
}

TEST_P(VideoShaderTest, HdrIsAsOnTheCpu) {
    for (const ColorSpec color :
         {ColorSpec{.matrix = ColorMatrix::Bt2020}, ColorSpec{.matrix = ColorMatrix::Bt2020, .transfer = Transfer::Pq},
          ColorSpec{.matrix = ColorMatrix::Bt2020, .transfer = Transfer::Pq, .peak = 4000},
          ColorSpec{.matrix = ColorMatrix::Bt2020, .transfer = Transfer::Pq, .peak = 150},
          ColorSpec{.matrix = ColorMatrix::Bt709, .transfer = Transfer::Pq},
          ColorSpec{.matrix = ColorMatrix::Bt2020, .fullRange = true, .transfer = Transfer::Pq},
          ColorSpec{.matrix = ColorMatrix::Bt2020, .transfer = Transfer::Hlg},
          ColorSpec{.matrix = ColorMatrix::Bt709, .transfer = Transfer::Hlg}}) {
        SCOPED_TRACE(std::format("matrix {}, transfer {}, peak {}, full {}", std::to_underlying(color.matrix),
                                 std::to_underlying(color.transfer), color.peak, color.fullRange));
        expectLikeTheCpu(madePicture(PixelLayout::Nv12, 16, color, wholeWidth, wholeHeight), 2);
    }
}

TEST_P(VideoShaderTest, FilesAreAsOnTheCpu) {
    if (const auto made = platformDecoder(); !made) GTEST_SKIP() << made.error();
    std::vector<std::string> names{"moving.mp4",     "moving-vp9.mp4", "moving-hevc.mp4", "moving-av1.mp4",
                                   "moving-hdr.mp4", "odd.mp4",        "bframes.mp4",     "wide.mp4",
                                   "deep.mp4",       "deep422.mp4",    "full444.mp4",     "hdr10.mp4",
                                   "hdr10-av1.mp4",  "hlg.mp4",        "hlg-av1.mp4",     "cropped.mp4",
                                   "odd-vp9.mp4"};
#if defined(__linux__) && !defined(__ANDROID__)
    names.append_range(imlui::test::clipsOfTheUsers());
#endif
    for (const std::string& name : names)
        for (const bool gpu : {true, false}) {
            // Mesa 26.0's VA-API over Direct3D 12 crashes on it, in the ffmpeg program too.
            if (gpu && name == "odd.mp4") continue;
            SCOPED_TRACE(std::format("{}, {}", name, gpu ? "on the GPU where it can" : "in software"));
            expectFileLikeTheCpu(name, gpu);
        }
}

// Y, U and V in one plane: the CPU converts it, and nobody has to ask.
TEST_P(VideoShaderTest, AFileTheShaderDoesntTakeIsShown) {
    if (const auto made = platformDecoder(); !made) GTEST_SKIP() << made.error();
    decodeBy(false);
    const auto decoder = platformDecoder({.gpu = false}).value();
    if (const auto info = decoder->open(fileSource("packed.mov")); !info) GTEST_SKIP() << info.error();
    const auto item = decoder->next();
    ASSERT_TRUE(item) << item.error();
    const Frame& decoded = std::get<Frame>(*item);
    ASSERT_EQ(decoded.layout, PixelLayout::Yuy2);
    push(decoded);
    const FrameCapture shot = frame([&](ImDrawList& list) {
        EXPECT_EQ(m_presenter->shader(), nullptr);
        list.AddImage(m_presenter->image(), {left, top},
                      {left + static_cast<float>(decoded.width), top + static_cast<float>(decoded.height)});
    });
    const std::vector<std::uint8_t> wanted = onCpu(decoded);
    for (int y = 0; y < decoded.height; ++y)
        for (int x = 0; x < decoded.width; ++x)
            ASSERT_LE(
                farthestChannel(pixelOf(shot.rgba, shot.width, x + static_cast<int>(left), y + static_cast<int>(top)),
                                pixelOf(wanted, decoded.width, x, y)),
                1)
                << x << ", " << y;
}

// As an element has it: the shader draws the picture, a copy of it is the CPU's, and the player says what decodes it.
TEST_P(VideoShaderTest, APlayersPictureIsTakenAsItIsDrawn) {
    if (const auto made = platformDecoder(); !made) GTEST_SKIP() << made.error();
    imlui::audio::newState();
    imlui::audio::setOffline(true);
    for (const std::string name : {"plain.mp4", "turned.mp4"}) // gray: nothing is between two colors
        for (const bool gpu : {true, false}) {
            SCOPED_TRACE(std::format("{}, {}", name, gpu ? "on the GPU where it can" : "in software"));
            decodeBy(gpu);
            Player player{fileSource(name), {.start = 0.3}};
            Playback::Picture shown;
            const auto draw = [&](ImDrawList& list) {
                shown = player.present(0);
                if (!shown.shader) return;
                shown.shader->begin(list, shown.constants);
                list.AddImage(shown.texture, {left, top}, {left + 160, top + 96});
                ShaderPicture::end(list);
            };
            const auto until = std::chrono::steady_clock::now() + std::chrono::seconds{20};
            for (double now = 0; !shown.shown && player.error().empty() && std::chrono::steady_clock::now() < until;
                 now += 0.01) {
                std::this_thread::sleep_for(std::chrono::milliseconds{1});
                imlui::runPosted();
                player.update(now);
                (void)frame(draw);
            }
            if (!player.error().empty()) {
                std::println("not looked at: {}", player.error()); // no decoder here
                continue;
            }
            const FrameCapture shot = frame(draw);
            ASSERT_NE(shown.shader, nullptr) << "it was converted on the CPU";
            EXPECT_EQ(shown.rotation, name == "turned.mp4" ? Rotation::Clockwise270 : Rotation::None);
            if (gpu)
                EXPECT_NE(player.decoding(), Decoding::Unknown);
            else
                EXPECT_EQ(player.decoding(), Decoding::Software);
            std::println("{}: {}", name, nameOf(player.decoding()));
            const auto taken = player.capture();
            ASSERT_TRUE(taken) << taken.error();
            ASSERT_EQ(std::pair(taken->width, taken->height), std::pair(160, 96));
            const std::vector<std::uint8_t> pixels = taken->convert ? taken->convert() : taken->pixels;
            ASSERT_EQ(pixels.size(), rgbaBytes(160, 96));
            int farthest = 0;
            for (int y = 0; y < 96; ++y)
                for (int x = 0; x < 160; ++x)
                    farthest = std::max(farthest, farthestChannel(pixelOf(shot.rgba, shot.width, x + 10, y + 6),
                                                                  pixelOf(pixels, 160, x, y)));
            EXPECT_LE(farthest, 1);
        }
    shutdownPlayers();
    imlui::audio::setOffline(false);
}

// Between ImGui's own: under and over it, cut by a clip rect, with round corners, half transparent, under a popup.
TEST_P(VideoShaderTest, ItTakesItsPlaceInTheDrawOrder) {
    Cells white = madePicture(PixelLayout::Nv12, 8, {.fullRange = true}, wholeWidth, wholeHeight);
    std::ranges::fill(std::span{white.bytes}.first(wholeWidth * wholeHeight), std::uint8_t{255});
    std::ranges::fill(std::span{white.bytes}.subspan(wholeWidth * wholeHeight), std::uint8_t{128});
    push(white.frame);
    constexpr ImU32 red = 0xFF0000FF;
    constexpr ImU32 green = 0xFF00FF00;
    const FrameCapture shot = frame([&](ImDrawList& list) {
        list.AddRectFilled({0, 0}, {40, 40}, red); // under
        list.PushClipRect({20, 20}, {100, 80}, true);
        picture(list);
        list.PopClipRect();
        list.AddRectFilled({60, 40}, {80, 60}, green); // over
        const ShaderPicture& shader = *m_presenter->shader();
        shader.begin(list, m_presenter->constants());
        list.AddImageRounded(m_presenter->image(), {200, 20}, {300, 120}, {0, 0}, {1, 1}, 0xFFFFFFFF, 40);
        list.AddImage(m_presenter->image(), {200, 140}, {240, 180}, {0, 0}, {1, 1}, 0x80FFFFFF);
        ShaderPicture::end(list);
    });
    const auto at = [&](int x, int y) { return pixelOf(shot.rgba, shot.width, x, y); };
    constexpr Rgb whole{255, 255, 255};
    constexpr Rgb background{0, 0, 255};
    EXPECT_EQ(at(15, 15), (Rgb{255, 0, 0})) << "left of the clip rect: what is under it";
    EXPECT_EQ(at(25, 25), whole);
    EXPECT_EQ(at(95, 75), whole);
    EXPECT_EQ(at(105, 50), background) << "right of the clip rect";
    EXPECT_EQ(at(50, 85), background) << "below it";
    EXPECT_EQ(at(70, 50), (Rgb{0, 255, 0})) << "ImGui's own shader again";
    EXPECT_EQ(at(250, 70), whole);
    EXPECT_EQ(at(202, 22), background) << "a round corner";
    EXPECT_LE(farthestChannel(at(220, 160), {128, 128, 255}), 1) << "half transparent";
}

TEST_P(VideoShaderTest, APopupLiesOverIt) {
    Cells white = madePicture(PixelLayout::Nv12, 8, {.fullRange = true}, wholeWidth, wholeHeight);
    std::ranges::fill(std::span{white.bytes}.first(wholeWidth * wholeHeight), std::uint8_t{255});
    std::ranges::fill(std::span{white.bytes}.subspan(wholeWidth * wholeHeight), std::uint8_t{128});
    push(white.frame);
    const auto draw = [&](ImDrawList&) {
        ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4{0, 1, 0, 1});
        ImGui::SetNextWindowPos({0, 0});
        ImGui::SetNextWindowSize({300, 200});
        ImGui::Begin("video", nullptr, ImGuiWindowFlags_NoDecoration);
        picture(*ImGui::GetWindowDrawList());
        if (!ImGui::IsPopupOpen("over")) ImGui::OpenPopup("over");
        ImGui::SetNextWindowPos({40, 30});
        ImGui::SetNextWindowSize({50, 40});
        if (ImGui::BeginPopup("over")) ImGui::EndPopup();
        ImGui::End();
        ImGui::PopStyleColor();
    };
    (void)frame(draw);
    (void)frame(draw);
    const FrameCapture shot = frame(draw);
    EXPECT_EQ(pixelOf(shot.rgba, shot.width, 65, 50), (Rgb{0, 255, 0}));
    EXPECT_EQ(pixelOf(shot.rgba, shot.width, 30, 50), (Rgb{255, 255, 255}));
}

// A torn-off window has a render pass of its own. Its pixels aren't read back: this is for the calls, which a wrong
// pass makes fail (the app window's is over by then).
TEST_P(VideoShaderTest, ItIsDrawnInAWindowOutsideToo) {
    push(madePicture(PixelLayout::Nv12, 8, {}, wholeWidth, wholeHeight).frame);
    m_window.setViewports(true);
    int windows = 0;
    for (int i = 0; i < 8; ++i) {
        m_window.pollEvents();
        m_window.beginFrame();
        (void)m_presenter->present(0, false);
        const ImVec2 at = ImGui::GetMainViewport()->Pos;
        ImGui::SetNextWindowPos({at.x + 500, at.y + 50});
        ImGui::SetNextWindowSize({220, 160});
        ImGui::Begin("outside", nullptr, ImGuiWindowFlags_NoFocusOnAppearing);
        const ImVec2 to = ImGui::GetCursorScreenPos();
        picture(*ImGui::GetWindowDrawList(), to.x, to.y);
        ImGui::End();
        m_window.endFrame(0.0F, 0.0F, 1.0F);
        windows = std::max(windows, ImGui::GetPlatformIO().Viewports.Size);
    }
    EXPECT_EQ(windows, 2);
    EXPECT_FALSE(m_window.shouldClose());
    EXPECT_TRUE(m_presenter->shader()->alive());
}

// Paused, with no frame to come: the picture is there again.
TEST_P(VideoShaderTest, ItComesBackAfterALostDevice) {
    const Cells made = madePicture(PixelLayout::Nv12, 16, {}, wholeWidth, wholeHeight);
    push(made.frame);
    const FrameCapture before = frame([&](ImDrawList& list) { picture(list); });
    m_window.simulateDeviceLoss();
    ASSERT_FALSE(m_window.background());
    const FrameCapture after = frame([&](ImDrawList& list) { picture(list); });
    EXPECT_TRUE(before.rgba == after.rgba);
    // One size after another, each let go while the frame before may still draw it.
    for (int i = 1; i < 12; ++i) {
        push(madePicture(PixelLayout::Nv12, i % 2 == 0 ? 8 : 16, {}, wholeWidth - i, wholeHeight).frame);
        (void)frame([&](ImDrawList& list) { picture(list); });
    }
}

INSTANTIATE_TEST_SUITE_P(Renderers, VideoShaderTest, ::testing::ValuesIn(renderers), [](const auto& test) {
    switch (test.param) {
    case GraphicsApi::OpenGL: return "OpenGL";
    case GraphicsApi::Direct3D12: return "Direct3D12";
    default: return "Vulkan";
    }
});
