// Tests for the video feature's converter (imlui.features.video.convert): every layout, both matrices and both ranges
// against the standards' formulas computed here in floating point, known colors, odd sizes, padded and bottom-up rows,
// samples of more than 8 bits, PQ, HLG and BT.2020 on a screen without them, and what it refuses.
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

namespace {

/// A gray or colored 4 x 4 frame of samples of more than 8 bits (`shift`: how far they are from the low end).
struct DeepFrame {
    std::array<std::vector<std::uint16_t>, 3> memory;
    Frame frame;
};

DeepFrame makeDeep(PixelLayout layout, int bits, ColorSpec spec, std::array<int, 3> yuv, int shift = 0) {
    DeepFrame made;
    made.frame = {.width = 4, .height = 4, .layout = layout, .bits = bits, .color = spec};
    constexpr std::ptrdiff_t samples = 5; // a sample of padding
    for (std::size_t p = 0; p < 3; ++p) {
        made.memory[p].assign(static_cast<std::size_t>(samples) * 4, static_cast<std::uint16_t>(yuv[p] << shift));
        if (layout == PixelLayout::Nv12 && p == 1)
            for (std::size_t i = 0; i < made.memory[p].size(); ++i)
                made.memory[p][i] =
                    static_cast<std::uint16_t>(yuv[i % static_cast<std::size_t>(samples) % 2 == 0 ? 1 : 2] << shift);
        made.frame.planes[p] = {.data = reinterpret_cast<const std::uint8_t*>(made.memory[p].data()),
                                .stride = samples * 2};
    }
    return made;
}

ConvertedRgb deepColor(const DeepFrame& made) {
    const auto pixels = convertedPixels(made.frame);
    const ConvertedRgb last = rgbAt(pixels, 4, 3, 3);
    EXPECT_EQ(rgbAt(pixels, 4, 0, 0), last);
    return last;
}

/// ST 2084's number for a light.
double pqNumber(double nits) {
    const double p = std::pow(nits / 10000, 0.1593017578125);
    return std::pow((0.8359375 + 18.8515625 * p) / (1 + 18.6875 * p), 78.84375);
}

/// Red, green and blue in BT.2020's numbers of 0 to 1 as 10-bit Y, U and V in limited range.
std::array<int, 3> deepYuv(std::array<double, 3> rgb) {
    const double y = 0.2627 * rgb[0] + 0.6780 * rgb[1] + 0.0593 * rgb[2];
    return {static_cast<int>(std::lround(64 + 876 * y)),
            static_cast<int>(std::lround(512 + 896 * (rgb[2] - y) / 1.8814)),
            static_cast<int>(std::lround(512 + 896 * (rgb[0] - y) / 1.4746))};
}

/// What a screen whose white is 203 nits shows for a light it can.
int shown(double nits) { return static_cast<int>(std::lround(255 * std::pow(nits / 203, 1 / 2.2))); }

constexpr ColorSpec hdr10{.matrix = ColorMatrix::Bt2020, .transfer = Transfer::Pq};
constexpr ColorSpec hlg{.matrix = ColorMatrix::Bt2020, .transfer = Transfer::Hlg};

} // namespace

// The bars of a test card in 10 bits, by their published numbers, in what FFmpeg, Media Foundation and Android give.
TEST(VideoConvert, SamplesOfMoreThanEightBits) {
    struct Bar {
        std::array<int, 3> yuv;
        ConvertedRgb rgb;
    };
    // BT.709 at 100 %, limited range.
    constexpr std::array bars{
        Bar{.yuv = {64, 512, 512}, .rgb = {0, 0, 0}},       Bar{.yuv = {940, 512, 512}, .rgb = {255, 255, 255}},
        Bar{.yuv = {250, 409, 960}, .rgb = {255, 0, 0}},    Bar{.yuv = {691, 167, 105}, .rgb = {0, 255, 0}},
        Bar{.yuv = {127, 960, 471}, .rgb = {0, 0, 255}},    Bar{.yuv = {754, 615, 64}, .rgb = {0, 255, 255}},
        Bar{.yuv = {502, 512, 512}, .rgb = {128, 128, 128}}};
    for (const Bar& bar : bars) {
        for (const PixelLayout layout : {PixelLayout::Nv12, PixelLayout::I420, PixelLayout::I422, PixelLayout::I444})
            expectNear(deepColor(makeDeep(layout, 10, {}, bar.yuv)), bar.rgb, 1, specName(layout, {}));
        expectNear(deepColor(makeDeep(PixelLayout::Nv12, 16, {}, bar.yuv, 6)), bar.rgb, 1, "P010");
        const std::array<int, 3> twelve{bar.yuv[0] * 4, bar.yuv[1] * 4, bar.yuv[2] * 4};
        expectNear(deepColor(makeDeep(PixelLayout::I422, 12, {}, twelve)), bar.rgb, 1, "12 bits");
    }
    const ColorSpec full{.matrix = ColorMatrix::Bt601, .fullRange = true};
    EXPECT_EQ(deepColor(makeDeep(PixelLayout::I444, 10, full, {1023, 512, 512})), (ConvertedRgb{255, 255, 255}));
    EXPECT_EQ(deepColor(makeDeep(PixelLayout::I444, 10, full, {0, 512, 512})), (ConvertedRgb{0, 0, 0}));
    // The highest samples there are, all at once: nothing wraps around.
    EXPECT_EQ(deepColor(makeDeep(PixelLayout::I444, 16, hdr10, {65535, 65535, 65535}))[0], 255);
    EXPECT_EQ(deepColor(makeDeep(PixelLayout::I444, 16, {}, {65535, 65535, 0}))[2], 255);
}

// U and V for two pixels of a row only, or for each: the other rows and columns are their own.
TEST(VideoConvert, FinerChroma) {
    const std::vector<std::uint8_t> luma(16, 128);
    const std::vector<std::uint8_t> chroma{90,  128, 128, 128, 128, 128, 128, 128,
                                           128, 128, 170, 128, 128, 128, 128, 128};
    Frame frame{.width = 4,
                .height = 4,
                .layout = PixelLayout::I444,
                .planes = {{{.data = luma.data(), .stride = 4},
                            {.data = chroma.data(), .stride = 4},
                            {.data = luma.data(), .stride = 4}}}};
    auto pixels = convertedPixels(frame);
    for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 4; ++x)
            expectNear(rgbAt(pixels, 4, x, y),
                       referenceRgb({128, chroma[static_cast<std::size_t>(y * 4 + x)], 128}, frame.color), 1,
                       std::format("4:4:4 at {}, {}", x, y));
    frame.layout = PixelLayout::I422;
    frame.planes[1].stride = 2;
    pixels = convertedPixels(frame);
    for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 4; ++x)
            expectNear(rgbAt(pixels, 4, x, y),
                       referenceRgb({128, chroma[static_cast<std::size_t>(y * 2 + x / 2)], 128}, frame.color), 1,
                       std::format("4:2:2 at {}, {}", x, y));
}

// HDR10 on a screen without HDR: what is no brighter than such a screen as it is, the brightest its white, and paper
// white between them, neither gray nor lost in the white.
TEST(VideoConvert, MapsPqToTheScreen) {
    const auto gray = [](double nits, float peak = usualPeak) {
        ColorSpec spec = hdr10;
        spec.peak = peak;
        const double n = pqNumber(nits);
        const ConvertedRgb rgb = deepColor(makeDeep(PixelLayout::I420, 10, spec, deepYuv({n, n, n})));
        EXPECT_NEAR(rgb[0], rgb[1], 1) << nits;
        EXPECT_NEAR(rgb[2], rgb[1], 1) << nits;
        return rgb[1];
    };
    EXPECT_EQ(gray(0), 0);
    for (const double nits : {1.0, 5.0, 26.0, 60.0})
        EXPECT_NEAR(gray(nits), shown(nits), 2) << nits;
    EXPECT_GE(gray(203), 220);
    EXPECT_LE(gray(203), 238);
    int before = 0;
    for (const double nits : {10, 50, 100, 200, 400, 600}) {
        EXPECT_GT(gray(nits), before) << nits;
        before = gray(nits);
    }
    EXPECT_GE(gray(1000), 254);
    EXPECT_EQ(gray(4000), 255);
    // One that says it goes to 4000 keeps something for that; one that never leaves the screen's range stays.
    EXPECT_LT(gray(600, 4000), gray(600) - 5);
    EXPECT_NEAR(gray(150, 200), shown(150), 2);
}

// Colors that BT.709 has come out as they are there, from BT.2020's red, green and blue.
TEST(VideoConvert, BringsWideColorsToTheScreen) {
    constexpr std::array<std::array<double, 3>, 5> colors{
        {{50, 0, 0}, {0, 50, 0}, {0, 0, 50}, {60, 30, 20}, {10, 40, 60}}};
    for (const auto& c : colors) {
        const std::array<double, 3> wide{0.6274 * c[0] + 0.3293 * c[1] + 0.0433 * c[2],
                                         0.0691 * c[0] + 0.9195 * c[1] + 0.0114 * c[2],
                                         0.0164 * c[0] + 0.0880 * c[1] + 0.8956 * c[2]};
        const auto got = deepColor(
            makeDeep(PixelLayout::I444, 10, hdr10, deepYuv({pqNumber(wide[0]), pqNumber(wide[1]), pqNumber(wide[2])})));
        for (std::size_t i = 0; i < 3; ++i) // near black a step of 10 bits is several of the screen's
            EXPECT_NEAR(got[i], shown(c[i]), c[i] == 0 ? 14 : 4) << c[0] << ' ' << c[1] << ' ' << c[2] << ": " << i;
    }
    // BT.2020 without HDR: gray stays, and a red it alone has is the screen's.
    const ColorSpec wideSdr{.matrix = ColorMatrix::Bt2020};
    expectNear(deepColor(makeDeep(PixelLayout::I420, 10, wideSdr, {502, 512, 512})), {128, 128, 128}, 1, "gray");
    expectNear(deepColor(makeDeep(PixelLayout::I420, 10, wideSdr, deepYuv({1, 0, 0}))), {255, 0, 0}, 1, "red");
}

// HLG: 75 % is paper white (BT.2408), 100 % the brightest; the same picture in PQ looks the same.
TEST(VideoConvert, MapsHlgToTheScreen) {
    const auto gray = [](double number) {
        return deepColor(makeDeep(PixelLayout::Nv12, 16, hlg, deepYuv({number, number, number}), 6))[1];
    };
    EXPECT_EQ(gray(0), 0);
    EXPECT_GE(gray(1), 254);
    const double n = pqNumber(203);
    EXPECT_NEAR(gray(0.75), deepColor(makeDeep(PixelLayout::I420, 10, hdr10, deepYuv({n, n, n})))[1], 2);
    // 38 % is gray card, 26 nits.
    EXPECT_NEAR(gray(0.38), shown(26), 3);
}

// A phone's codec may give 8 bits of an HDR video: mapped as well.
TEST(VideoConvert, MapsHdrInEightBits) {
    const MadeFrame white =
        makeYuv(PixelLayout::Nv12, 4, 4, hdr10, 0, [](int, int) { return YuvTriple{181, 128, 128}; });
    EXPECT_GE(rgbAt(convertedPixels(white.frame), 4, 0, 0)[0], 253);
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
    EXPECT_TRUE(refuses([](Frame& f) { f.bits = 10; }));                  // 8 bytes a row
    EXPECT_TRUE(refuses([](Frame& f) { f.bits = 17; }));
    EXPECT_EQ(out, untouched);
    EXPECT_EQ(rgbaBytes(0, 5), 0U);
    EXPECT_EQ(rgbaBytes(-1, -5), 0U);
}

TEST(VideoFrame, PixelsThatArentSquare) {
    using Size = std::pair<int, int>;
    EXPECT_EQ(displaySize(1440, 1080, 4, 3), (Size{1920, 1080}));
    EXPECT_EQ(displaySize(720, 576, 64, 45), (Size{1024, 576}));
    EXPECT_EQ(displaySize(720, 480, 8, 9), (Size{720, 540})) << "narrow ones: taller, not fewer columns";
    EXPECT_EQ(displaySize(160, 96, 1, 1), (Size{160, 96}));
    // Not said, or nonsense.
    EXPECT_EQ(displaySize(160, 96, 0, 1), (Size{160, 96}));
    EXPECT_EQ(displaySize(160, 96, 1, 0), (Size{160, 96}));
    EXPECT_EQ(displaySize(160, 96, -4, 3), (Size{160, 96}));
    EXPECT_EQ(displaySize(160, 96, 4000000000, 1), (Size{160, 96}));
}

TEST(VideoFrame, TheBrightestOfAnHdrVideo) {
    EXPECT_EQ(hdrPeak(0, 0), usualPeak);
    EXPECT_EQ(hdrPeak(0, 4000), 4000);
    EXPECT_EQ(hdrPeak(1200, 4000), 1200) << "its brightest pixel, not the screen it was made on";
    EXPECT_EQ(hdrPeak(0, 1e9), 10000);
    EXPECT_EQ(hdrPeak(1, 1), usualPeak);
}
