// Tests for the video feature's converter (imlui.features.video.convert): every layout, both matrices and both ranges
// against the standards' formulas computed here in floating point, known colors, odd sizes, padded and bottom-up rows,
// and what it refuses.
#include <gtest/gtest.h>

import std;

import imlui.features.video.convert;
import imlui.features.video.frame;

using namespace imlui::video;

namespace {

using ConvertedRgb = std::array<int, 3>;
using YuvTriple = std::array<std::uint8_t, 3>;
using YuvAt = std::function<YuvTriple(int x, int y)>;

constexpr std::uint8_t paddingByte = 0xAB;

constexpr std::array allSpecs{ColorSpec{.matrix = ColorMatrix::Bt601, .fullRange = false},
                              ColorSpec{.matrix = ColorMatrix::Bt601, .fullRange = true},
                              ColorSpec{.matrix = ColorMatrix::Bt709, .fullRange = false},
                              ColorSpec{.matrix = ColorMatrix::Bt709, .fullRange = true}};
constexpr std::array yuvLayouts{PixelLayout::Nv12, PixelLayout::I420, PixelLayout::Yuy2};

/// The standard's own numbers (BT.601 and BT.709, R'G'B' from Y'CbCr), not the converter's derivation of them.
ConvertedRgb referenceRgb(YuvTriple yuv, ColorSpec spec) {
    const bool sd = spec.matrix == ColorMatrix::Bt601;
    const double y = spec.fullRange ? yuv[0] : (yuv[0] - 16) * 255.0 / 219.0;
    const double scale = spec.fullRange ? 1.0 : 255.0 / 224.0;
    const double cb = (yuv[1] - 128) * scale;
    const double cr = (yuv[2] - 128) * scale;
    const auto byte = [](double v) { return static_cast<int>(std::lround(std::clamp(v, 0.0, 255.0))); };
    return {byte(y + (sd ? 1.402 : 1.5748) * cr),
            byte(y - (sd ? 0.344136 : 0.187324) * cb - (sd ? 0.714136 : 0.468124) * cr),
            byte(y + (sd ? 1.772 : 1.8556) * cb)};
}

/// A frame made of `yuv`, asked at each pixel for Y and at the first of each pair (and row pair) for U and V, its rows
/// `padding` bytes longer than they need be.
struct MadeFrame {
    std::array<std::vector<std::uint8_t>, 3> memory;
    Frame frame;
};

MadeFrame makeYuv(PixelLayout layout, int width, int height, ColorSpec spec, int padding, const YuvAt& yuv) {
    MadeFrame made;
    made.frame = {.width = width, .height = height, .layout = layout, .color = spec};
    const int pairs = (width + 1) / 2;
    const int chromaRows = (height + 1) / 2;
    const auto plane = [&](std::size_t index, int rowBytes, int rows, const std::function<int(int, int)>& byteAt) {
        const int stride = rowBytes + padding;
        std::vector<std::uint8_t>& bytes = made.memory[index];
        bytes.assign(static_cast<std::size_t>(stride * rows), paddingByte);
        for (int row = 0; row < rows; ++row)
            for (int i = 0; i < rowBytes; ++i)
                bytes[static_cast<std::size_t>(row * stride + i)] = static_cast<std::uint8_t>(byteAt(i, row));
        made.frame.planes[index] = {.data = bytes.data(), .stride = stride};
    };
    if (layout == PixelLayout::Yuy2) {
        plane(0, pairs * 4, height, [&](int i, int row) -> int {
            const int first = i / 4 * 2;
            if (i % 2 == 0) return yuv(std::min(i / 2, width - 1), row)[0];
            return yuv(first, row)[i % 4 == 1 ? 1 : 2];
        });
        return made;
    }
    plane(0, width, height, [&](int x, int row) -> int { return yuv(x, row)[0]; });
    if (layout == PixelLayout::Nv12) {
        plane(1, pairs * 2, chromaRows,
              [&](int i, int row) -> int { return yuv(i / 2 * 2, row * 2)[i % 2 == 0 ? 1 : 2]; });
    } else {
        plane(1, pairs, chromaRows, [&](int i, int row) -> int { return yuv(i * 2, row * 2)[1]; });
        plane(2, pairs, chromaRows, [&](int i, int row) -> int { return yuv(i * 2, row * 2)[2]; });
    }
    return made;
}

std::vector<std::uint8_t> convertedPixels(const Frame& frame) {
    std::vector<std::uint8_t> out(rgbaBytes(frame.width, frame.height));
    EXPECT_TRUE(convertToRgba(frame, out));
    return out;
}

ConvertedRgb rgbAt(const std::vector<std::uint8_t>& pixels, int width, int x, int y) {
    const std::size_t i = static_cast<std::size_t>(y * width + x) * 4;
    EXPECT_EQ(pixels[i + 3], 255) << x << ", " << y;
    return {pixels[i], pixels[i + 1], pixels[i + 2]};
}

void expectNear(ConvertedRgb got, ConvertedRgb want, int tolerance, const std::string& where) {
    for (std::size_t c = 0; c < 3; ++c)
        EXPECT_NEAR(got[c], want[c], tolerance) << where << ", channel " << c;
}

std::string specName(PixelLayout layout, ColorSpec spec) {
    return std::format("layout {} {} {}", std::to_underlying(layout),
                       spec.matrix == ColorMatrix::Bt601 ? "BT.601" : "BT.709", spec.fullRange ? "full" : "limited");
}

} // namespace

// The colors a test card has, by their published limited range numbers.
TEST(VideoConvert, KnownColors) {
    struct Known {
        ColorMatrix matrix;
        YuvTriple yuv;
        ConvertedRgb rgb;
    };
    const std::array known{
        Known{.matrix = ColorMatrix::Bt601, .yuv = {16, 128, 128}, .rgb = {0, 0, 0}},
        Known{.matrix = ColorMatrix::Bt601, .yuv = {235, 128, 128}, .rgb = {255, 255, 255}},
        Known{.matrix = ColorMatrix::Bt601, .yuv = {81, 90, 240}, .rgb = {255, 0, 0}},
        Known{.matrix = ColorMatrix::Bt601, .yuv = {145, 54, 34}, .rgb = {0, 255, 0}},
        Known{.matrix = ColorMatrix::Bt601, .yuv = {41, 240, 110}, .rgb = {0, 0, 255}},
        Known{.matrix = ColorMatrix::Bt709, .yuv = {63, 102, 240}, .rgb = {255, 0, 0}},
        Known{.matrix = ColorMatrix::Bt709, .yuv = {173, 42, 26}, .rgb = {0, 255, 0}},
        Known{.matrix = ColorMatrix::Bt709, .yuv = {32, 240, 118}, .rgb = {0, 0, 255}},
    };
    for (const Known& k : known)
        for (const PixelLayout layout : yuvLayouts) {
            const ColorSpec spec{.matrix = k.matrix, .fullRange = false};
            const MadeFrame made = makeYuv(layout, 4, 4, spec, 0, [&](int, int) { return k.yuv; });
            const auto pixels = convertedPixels(made.frame);
            // The published numbers are rounded to whole Y, U and V: two steps of RGB at most.
            expectNear(rgbAt(pixels, 4, 3, 3), k.rgb, 2, specName(layout, spec));
        }
}

// Every pixel against the formulas, for a picture whose Y, U and V all change, at sizes even and odd, with rows packed
// and padded.
TEST(VideoConvert, FollowsTheStandards) {
    const YuvAt gradient = [](int x, int y) {
        return YuvTriple{static_cast<std::uint8_t>((x * 23 + y * 41) % 256),
                         static_cast<std::uint8_t>((x * 37 + y * 11) % 256),
                         static_cast<std::uint8_t>((255 + x * 13 - y * 29 + 2560) % 256)};
    };
    for (const auto& [width, height] : std::array{std::pair{34, 18}, std::pair{33, 17}, std::pair{1, 1}})
        for (const int padding : {0, 13})
            for (const PixelLayout layout : yuvLayouts)
                for (const ColorSpec spec : allSpecs) {
                    const MadeFrame made = makeYuv(layout, width, height, spec, padding, gradient);
                    const auto pixels = convertedPixels(made.frame);
                    for (int y = 0; y < height; ++y)
                        for (int x = 0; x < width; ++x) {
                            const int chromaY = layout == PixelLayout::Yuy2 ? y : y / 2 * 2;
                            const YuvTriple chroma = gradient(x / 2 * 2, chromaY);
                            const ConvertedRgb want = referenceRgb({gradient(x, y)[0], chroma[1], chroma[2]}, spec);
                            expectNear(rgbAt(pixels, width, x, y), want, 1,
                                       std::format("{}, {}x{} padded {}, at {}, {}", specName(layout, spec), width,
                                                   height, padding, x, y));
                        }
                    if (HasFailure()) return; // one combination's lines are enough
                }
}

// Every Y, U and V there is, at the ends included: nothing wraps around.
TEST(VideoConvert, ClampsAtTheEnds) {
    for (const ColorSpec spec : allSpecs)
        for (int u = 0; u <= 255; u += 15)
            for (int v = 0; v <= 255; v += 15) {
                const YuvAt ramp = [&](int x, int) {
                    return YuvTriple{static_cast<std::uint8_t>(x), static_cast<std::uint8_t>(u),
                                     static_cast<std::uint8_t>(v)};
                };
                const auto pixels = convertedPixels(makeYuv(PixelLayout::I420, 256, 1, spec, 0, ramp).frame);
                for (int x = 0; x < 256; ++x)
                    expectNear(rgbAt(pixels, 256, x, 0), referenceRgb(ramp(x, 0), spec), 1,
                               std::format("{} {} {} {}", specName(PixelLayout::I420, spec), x, u, v));
                if (HasFailure()) return;
            }
}

TEST(VideoConvert, RgbLayouts) {
    // Two pixels a row, two rows, five bytes of padding; the fourth byte is a decoder's garbage.
    const std::vector<std::uint8_t> memory{1, 2, 3, 0, 4,  5,  6,  9, 0, 0, 0, 0, 0, //
                                           7, 8, 9, 0, 10, 11, 12, 0, 0, 0, 0, 0, 0};
    Frame frame{
        .width = 2, .height = 2, .layout = PixelLayout::Rgba, .planes = {{{.data = memory.data(), .stride = 13}}}};
    EXPECT_EQ(convertedPixels(frame),
              (std::vector<std::uint8_t>{1, 2, 3, 255, 4, 5, 6, 255, 7, 8, 9, 255, 10, 11, 12, 255}));
    frame.layout = PixelLayout::Bgra;
    EXPECT_EQ(convertedPixels(frame),
              (std::vector<std::uint8_t>{3, 2, 1, 255, 6, 5, 4, 255, 9, 8, 7, 255, 12, 11, 10, 255}));
    // Bottom-up: the first row is the last in memory.
    frame.planes[0] = {.data = memory.data() + 13, .stride = -13};
    EXPECT_EQ(convertedPixels(frame),
              (std::vector<std::uint8_t>{9, 8, 7, 255, 12, 11, 10, 255, 3, 2, 1, 255, 6, 5, 4, 255}));
}

TEST(VideoConvert, RefusesWhatIsntAFrame) {
    const MadeFrame made = makeYuv(PixelLayout::Nv12, 4, 4, {}, 0, [](int, int) { return YuvTriple{1, 2, 3}; });
    std::vector<std::uint8_t> out(rgbaBytes(4, 4), 7);
    const std::vector<std::uint8_t> untouched = out;

    EXPECT_FALSE(convertToRgba(made.frame, std::span{out}.first(out.size() - 1)));
    const auto refuses = [&](const std::function<void(Frame&)>& change) {
        Frame frame = made.frame;
        change(frame);
        return !convertToRgba(frame, out);
    };
    EXPECT_TRUE(refuses([](Frame& f) { f.width = 0; }));
    EXPECT_TRUE(refuses([](Frame& f) { f.height = -4; }));
    EXPECT_TRUE(refuses([](Frame& f) { f.planes[1].data = nullptr; }));
    EXPECT_TRUE(refuses([](Frame& f) { f.planes[0].stride = 3; }));
    EXPECT_TRUE(refuses([](Frame& f) { f.layout = PixelLayout::I420; })); // its third plane isn't there
    EXPECT_TRUE(refuses([](Frame& f) { f.layout = PixelLayout::Rgba; })); // 16 bytes a row
    EXPECT_EQ(out, untouched);
    EXPECT_EQ(rgbaBytes(0, 5), 0U);
    EXPECT_EQ(rgbaBytes(-1, -5), 0U);
}
