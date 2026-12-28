// A camera's raw pictures as frames (imlui.features.camera.raw_picture): each layout to the right colors through the
// video feature's conversion, with padded rows and odd sizes, and those that are damaged; Motion JPEG without its
// tables.
#include <gtest/gtest.h>

import std;

import imlui.features.camera.motion_jpeg;
import imlui.features.camera.raw_picture;
import imlui.features.video.convert;
import imlui.features.video.frame;
import imlui.image.decode;
import imlui.image.encode;

using namespace imlui;
using namespace imlui::camera;

namespace {

struct Yuv {
    std::uint8_t y, u, v;
};
/// Orange and blue in BT.601, full range: Y = 0.299 R + 0.587 G + 0.114 B, U and V around 128.
constexpr Yuv orange{.y = 158, .u = 39, .v = 197};
constexpr Yuv blue{.y = 50, .u = 233, .v = 107};
constexpr std::array<int, 3> orangeRgb{255, 139, 0};
constexpr std::array<int, 3> blueRgb{21, 29, 236};

/// A picture whose left half is orange and whose right half is blue; each row has `padding` bytes of another color
/// more.
struct Picture {
    std::vector<std::uint8_t> bytes;
    int stride = 0;
};
Picture twoColors(RawLayout layout, int width, int height, int padding) {
    Picture p;
    const auto at = [&](int x) { return x < width / 2 ? orange : blue; };
    const auto pad = [&](int count) { p.bytes.insert(p.bytes.end(), static_cast<std::size_t>(count), 255); };
    if (layout == RawLayout::Yuy2) {
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                p.bytes.push_back(at(x).y);
                p.bytes.push_back(x % 2 == 0 ? at(x).u : at(x).v);
            }
            pad(padding);
        }
        p.stride = width * 2 + padding;
        return p;
    }
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x)
            p.bytes.push_back(at(x).y);
        pad(padding);
    }
    p.stride = width + padding;
    if (layout == RawLayout::Nv12) {
        for (int y = 0; y < height; y += 2) {
            for (int x = 0; x < width; x += 2)
                p.bytes.insert(p.bytes.end(), {at(x).u, at(x).v});
            pad(p.stride - (width + 1) / 2 * 2);
        }
        return p;
    }
    const bool vFirst = layout == RawLayout::Yv12;
    for (const bool v : {vFirst, !vFirst}) {
        for (int y = 0; y < height; y += 2) {
            for (int x = 0; x < width; x += 2)
                p.bytes.push_back(v ? at(x).v : at(x).u);
            pad((p.stride + 1) / 2 - (width + 1) / 2);
        }
    }
    return p;
}

void expectTwoColors(const video::Frame& frame, int width, int height) {
    ASSERT_EQ(frame.width, width);
    ASSERT_EQ(frame.height, height);
    std::vector<std::uint8_t> rgba(video::rgbaBytes(width, height));
    ASSERT_TRUE(video::convertToRgba(frame, rgba));
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const std::array<int, 3>& color = x < width / 2 ? orangeRgb : blueRgb;
            for (std::size_t c = 0; c < 3; ++c)
                ASSERT_NEAR(rgba[static_cast<std::size_t>(y * width + x) * 4 + c], color[c], 2)
                    << x << "," << y << " channel " << c;
        }
    }
}

RawPicture rawOf(RawLayout layout, int width, int height, const Picture& p) {
    return {.width = width,
            .height = height,
            .layout = layout,
            .bytes = std::as_bytes(std::span{p.bytes}),
            .stride = p.stride,
            .color = {.matrix = video::ColorMatrix::Bt601, .fullRange = true}};
}

/// `jpeg` as webcams send it: without its Huffman tables.
std::vector<std::byte> withoutTables(const std::vector<std::byte>& jpeg) {
    const auto at = [&](std::size_t i) { return std::to_integer<std::size_t>(jpeg[i]); };
    std::vector<std::byte> out(jpeg.begin(), jpeg.begin() + 2);
    std::size_t i = 2;
    while (at(i + 1) != 0xDA) {
        const std::size_t end = i + 2 + (at(i + 2) << 8 | at(i + 3));
        if (at(i + 1) != 0xC4)
            out.insert(out.end(), jpeg.begin() + static_cast<std::ptrdiff_t>(i),
                       jpeg.begin() + static_cast<std::ptrdiff_t>(end));
        i = end;
    }
    out.insert(out.end(), jpeg.begin() + static_cast<std::ptrdiff_t>(i), jpeg.end());
    return out;
}

/// A picture with something in every block, so that all the tables are used.
std::vector<std::uint8_t> busyPicture(int width, int height) {
    std::vector<std::uint8_t> rgba;
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            rgba.insert(rgba.end(), {static_cast<std::uint8_t>(x * 7 + y * 3), static_cast<std::uint8_t>((x ^ y) * 9),
                                     static_cast<std::uint8_t>(x * y), 255});
    return rgba;
}

} // namespace

TEST(CameraRawPicture, EachLayoutHasTheSameColors) {
    for (const RawLayout layout : {RawLayout::Nv12, RawLayout::I420, RawLayout::Yv12, RawLayout::Yuy2}) {
        for (const int padding : {0, 12}) {
            for (const auto& [width, height] : {std::pair{8, 6}, std::pair{12, 5}}) {
                SCOPED_TRACE(
                    std::format("layout {} padding {} {}x{}", std::to_underlying(layout), padding, width, height));
                const Picture p = twoColors(layout, width, height, padding);
                RawPicture raw = rawOf(layout, width, height, p);
                if (padding == 0) raw.stride = 0; // not said
                const auto frame = frameOf(raw);
                ASSERT_TRUE(frame) << frame.error();
                expectTwoColors(*frame, width, height);
                raw.bytes = raw.bytes.first(raw.bytes.size() - 1);
                EXPECT_FALSE(frameOf(raw)); // cut short
            }
        }
    }
}

TEST(CameraRawPicture, RgbStaysAsItIs) {
    const std::vector<std::uint8_t> pixels{10, 20, 30, 0, 40, 50, 60, 0};
    const auto frame =
        frameOf({.width = 2, .height = 1, .layout = RawLayout::Rgba, .bytes = std::as_bytes(std::span{pixels})});
    ASSERT_TRUE(frame);
    std::vector<std::uint8_t> rgba(8);
    ASSERT_TRUE(video::convertToRgba(*frame, rgba));
    EXPECT_EQ(rgba, (std::vector<std::uint8_t>{10, 20, 30, 255, 40, 50, 60, 255}));
}

TEST(CameraRawPicture, WhatIsNoPictureIsRefused) {
    const std::vector<std::byte> bytes(64);
    EXPECT_FALSE(frameOf({.width = 0, .height = 4, .bytes = bytes}));
    EXPECT_FALSE(frameOf({.width = 4, .height = -4, .bytes = bytes}));
    EXPECT_FALSE(frameOf({.width = 4, .height = 4, .bytes = bytes, .stride = 2}));
    EXPECT_FALSE(frameOf({.width = 4, .height = 4, .bytes = bytes, .stride = -4}));
    EXPECT_FALSE(frameOf({.width = 4, .height = 4, .layout = RawLayout::MotionJpeg, .bytes = bytes}));
    EXPECT_FALSE(frameOf({.width = 4, .height = 4, .layout = RawLayout::MotionJpeg}));
}

TEST(CameraMotionJpeg, DecodesWithAndWithoutItsTables) {
    const std::vector<std::uint8_t> rgba = busyPicture(48, 32);
    const std::vector<std::byte> whole = encodeJpeg(48, 32, rgba, 90);
    const std::vector<std::byte> bare = withoutTables(whole);
    ASSERT_LT(bare.size() + 400, whole.size());
    const DecodedImage expected = decodeImage(whole);
    ASSERT_TRUE(expected.ok()) << expected.error;
    for (const auto& bytes : {whole, bare}) {
        const DecodedImage image = decodeMotionJpeg(bytes);
        ASSERT_TRUE(image.ok()) << image.error;
        EXPECT_TRUE(std::ranges::equal(image.rgba, expected.rgba));
    }
    std::vector<std::byte> padded = bare; // a driver gives its whole buffer
    padded.resize(padded.size() + 500);
    EXPECT_TRUE(decodeMotionJpeg(padded).ok());
}

TEST(CameraMotionJpeg, ADamagedOneIsAnErrorAndNoMore) {
    const std::vector<std::byte> bare = withoutTables(encodeJpeg(48, 32, busyPicture(48, 32), 90));
    for (std::size_t length = 0; length < bare.size(); length += 7)
        (void)decodeMotionJpeg(std::span{bare}.first(length));
    std::vector<std::byte> endless(64, std::byte{0xFF});
    endless[1] = std::byte{0xD8};
    EXPECT_FALSE(decodeMotionJpeg(endless).ok());
}
