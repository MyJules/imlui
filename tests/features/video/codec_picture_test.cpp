// Tests for where the pictures of Android's codecs lie in their buffers (imlui.features.video.codec_picture): the
// layouts devices have, made up here, each giving the same picture.
#include <gtest/gtest.h>

import std;

import imlui.features.video.codec_picture;
import imlui.features.video.frame;
import imlui.features.video.planes;

using namespace imlui::video;

namespace {

/// Each sample's own value, by plane and place in the whole picture.
std::uint8_t codecSample(std::size_t plane, std::size_t x, std::size_t y) {
    return static_cast<std::uint8_t>(plane * 80 + (x * 7 + y * 13) % 80);
}

/// A buffer of `size` bytes with the samples of a `width` x `height` picture where `planes` has them.
std::vector<std::uint8_t> codecBuffer(int width, int height, const std::array<CodecPlane, 3>& planes,
                                      std::size_t size) {
    std::vector<std::uint8_t> out(size, 255);
    for (std::size_t p = 0; p < 3; ++p) {
        const auto columns = static_cast<std::size_t>(p == 0 ? width : (width + 1) / 2);
        const auto rows = static_cast<std::size_t>(p == 0 ? height : (height + 1) / 2);
        for (std::size_t y = 0; y < rows; ++y)
            for (std::size_t x = 0; x < columns; ++x)
                out.at(planes[p].offset + y * planes[p].stride + x * planes[p].step) = codecSample(p, x, y);
    }
    return out;
}

/// `frame` holds the picture's samples from (`left`, `top`) on.
void expectSamples(const Frame& frame, int left, int top) {
    const bool interleaved = frame.layout == PixelLayout::Nv12;
    ASSERT_TRUE(interleaved || frame.layout == PixelLayout::I420);
    for (int y = 0; y < frame.height; ++y)
        for (int x = 0; x < frame.width; ++x) {
            ASSERT_EQ(frame.planes[0].data[y * frame.planes[0].stride + x],
                      codecSample(0, static_cast<std::size_t>(x + left), static_cast<std::size_t>(y + top)));
            for (std::size_t p = 1; p < 3; ++p) {
                const Plane& plane = frame.planes[interleaved ? 1 : p];
                const std::ptrdiff_t at = interleaved ? x / 2 * 2 + static_cast<std::ptrdiff_t>(p) - 1 : x / 2;
                ASSERT_EQ(
                    plane.data[y / 2 * plane.stride + at],
                    codecSample(p, static_cast<std::size_t>((x + left) / 2), static_cast<std::size_t>((y + top) / 2)))
                    << p << " at " << x << ", " << y;
            }
        }
}

/// Android's MediaImage2.
std::vector<std::byte> imageData(std::uint32_t bits, const std::array<CodecPlane, 3>& planes) {
    std::vector<std::uint32_t> words{1, 3, 16, 12, bits, bits > 8 ? 16U : 8U};
    for (std::size_t p = 0; p < 4; ++p) {
        const CodecPlane plane = p < 3 ? planes[p] : CodecPlane{};
        const std::uint32_t sampling = p == 0 ? 1 : 2;
        words.insert(words.end(), {static_cast<std::uint32_t>(plane.offset), static_cast<std::uint32_t>(plane.step),
                                   static_cast<std::uint32_t>(plane.stride), sampling, sampling});
    }
    const auto bytes = std::as_bytes(std::span{words});
    return {bytes.begin(), bytes.end()};
}

constexpr int planarColors = 19;
constexpr int semiPlanarColors = 21;
constexpr int flexibleColors = 0x7F420888;

} // namespace

TEST(VideoCodecPicture, TakesPlanarAndInterleavedChroma) {
    const std::array<CodecPlane, 3> planar{{{0, 1, 16}, {192, 1, 8}, {240, 1, 8}}};
    auto picture = codecPicture({.colorFormat = planarColors, .width = 16, .height = 12});
    ASSERT_TRUE(picture.has_value()) << picture.error();
    auto frame = copyCodecPicture(*picture, codecBuffer(16, 12, planar, 288));
    ASSERT_TRUE(frame.has_value());
    EXPECT_EQ(frame->layout, PixelLayout::I420);
    expectSamples(*frame, 0, 0);

    const std::array<CodecPlane, 3> interleaved{{{0, 1, 16}, {192, 2, 16}, {193, 2, 16}}};
    picture = codecPicture({.colorFormat = semiPlanarColors, .width = 16, .height = 12});
    ASSERT_TRUE(picture.has_value()) << picture.error();
    frame = copyCodecPicture(*picture, codecBuffer(16, 12, interleaved, 288));
    ASSERT_TRUE(frame.has_value());
    EXPECT_EQ(frame->layout, PixelLayout::Nv12);
    expectSamples(*frame, 0, 0);
}

TEST(VideoCodecPicture, LeavesPaddingAndWhatIsCroppedOut) {
    // 13 x 9 seen from (2, 2) of 16 x 12, in rows of 32 bytes, 16 to a plane.
    const std::array<CodecPlane, 3> planes{{{0, 1, 32}, {512, 2, 32}, {513, 2, 32}}};
    const auto picture =
        codecPicture({.colorFormat = semiPlanarColors,
                      .width = 16,
                      .height = 12,
                      .stride = 32,
                      .sliceHeight = 16,
                      .crop = CodecPictureFormat::Crop{.left = 2, .top = 2, .right = 14, .bottom = 10}});
    ASSERT_TRUE(picture.has_value()) << picture.error();
    EXPECT_EQ(picture->width, 13);
    EXPECT_EQ(picture->height, 9);
    const auto frame = copyCodecPicture(*picture, codecBuffer(16, 12, planes, 704));
    ASSERT_TRUE(frame.has_value());
    EXPECT_EQ(frame->width, 13);
    EXPECT_EQ(frame->height, 9);
    expectSamples(*frame, 2, 2);
}

TEST(VideoCodecPicture, BelievesTheSystemsDescriptionFirst) {
    // V before U, and a gap between the planes that no number tells.
    const std::array<CodecPlane, 3> planes{{{0, 1, 24}, {401, 2, 24}, {400, 2, 24}}};
    const auto description = imageData(8, planes);
    const auto picture = codecPicture(
        {.colorFormat = flexibleColors, .width = 16, .height = 12, .stride = 16, .imageData = description});
    ASSERT_TRUE(picture.has_value()) << picture.error();
    const auto frame = copyCodecPicture(*picture, codecBuffer(16, 12, planes, 544));
    ASSERT_TRUE(frame.has_value());
    EXPECT_EQ(frame->layout, PixelLayout::I420);
    expectSamples(*frame, 0, 0);
}

// P010, by its number and by the system's description: two bytes a sample, taken whole.
TEST(VideoCodecPicture, TakesTenBits) {
    constexpr int width = 16;
    constexpr int height = 12;
    constexpr std::size_t stride = 40;
    std::vector<std::uint8_t> buffer(stride * (height + 2 + height / 2), 255);
    const auto put = [&](std::size_t at, int value) {
        const auto sample = static_cast<std::uint16_t>(value << 6);
        std::memcpy(buffer.data() + at, &sample, sizeof sample);
    };
    const std::size_t chroma = stride * (height + 2);
    for (std::size_t y = 0; y < height; ++y)
        for (std::size_t x = 0; x < width; ++x) {
            put(y * stride + x * 2, static_cast<int>(100 + y * width + x));
            put(chroma + y / 2 * stride + x * 2, static_cast<int>(500 + y / 2 * width + x));
        }
    const auto description = imageData(10, {{{0, 2, stride}, {chroma, 4, stride}, {chroma + 2, 4, stride}}});
    for (const bool described : {false, true}) {
        CodecPictureFormat format{.colorFormat = 54,
                                  .width = width,
                                  .height = height,
                                  .stride = stride,
                                  .sliceHeight = height + 2,
                                  .crop = CodecPictureFormat::Crop{.left = 2, .top = 4, .right = 14, .bottom = 11}};
        if (described) format.imageData = description;
        const auto picture = codecPicture(format);
        ASSERT_TRUE(picture.has_value()) << picture.error();
        const auto frame = copyCodecPicture(*picture, buffer);
        ASSERT_TRUE(frame.has_value());
        EXPECT_EQ(frame->bits, 16);
        ASSERT_EQ(frame->layout, PixelLayout::Nv12);
        ASSERT_EQ(frame->width, 13);
        ASSERT_EQ(frame->height, 8);
        for (int y = 0; y < frame->height; ++y)
            for (int x = 0; x < frame->width; ++x) {
                const auto at = [&](std::size_t plane, int row) {
                    std::uint16_t sample = 0;
                    std::memcpy(&sample, frame->planes[plane].data + frame->planes[plane].stride * row + x * 2, 2);
                    return sample >> 6;
                };
                ASSERT_EQ(at(0, y), 100 + (y + 4) * width + x + 2);
                ASSERT_EQ(at(1, y / 2), 500 + (y / 2 + 2) * width + x + 2);
            }
        const std::size_t needed = chroma + (height / 2 - 1) * stride + width * 2;
        EXPECT_TRUE(copyCodecPicture(*picture, std::span{buffer}.first(needed)).has_value());
        EXPECT_FALSE(copyCodecPicture(*picture, std::span{buffer}.first(needed - 1)).has_value()) << "half a sample";
    }
}

// What devices really make of 1920 x 1080 and of an odd size: aligned rows, 1088 of them, a slice height that isn't the
// picture's, chroma in rows of its own, V first. Each is kept in planes of a kind the shader takes.
TEST(VideoCodecPicture, GivesEveryDevicesLayoutToTheShader) {
    struct Device {
        std::string_view what;
        CodecPictureFormat format;
        std::array<CodecPlane, 3> planes;
        std::size_t size;
        PixelLayout layout;
        bool described = false;
    };
    using Crop = CodecPictureFormat::Crop;
    constexpr Crop fullHd{.left = 0, .top = 0, .right = 1919, .bottom = 1079};
    const std::array devices{
        Device{.what = "interleaved, 1088 rows",
               .format = {.colorFormat = semiPlanarColors,
                          .width = 1920,
                          .height = 1088,
                          .stride = 1920,
                          .sliceHeight = 1088,
                          .crop = fullHd},
               .planes = {{{0, 1, 1920}, {2088960, 2, 1920}, {2088961, 2, 1920}}},
               .size = 3133440,
               .layout = PixelLayout::Nv12},
        Device{.what = "interleaved, rows of 2048 and 1120 of them",
               .format = {.colorFormat = 0x7FA30C04,
                          .width = 1920,
                          .height = 1080,
                          .stride = 2048,
                          .sliceHeight = 1120,
                          .crop = fullHd},
               .planes = {{{0, 1, 2048}, {2293760, 2, 2048}, {2293761, 2, 2048}}},
               .size = 3440640,
               .layout = PixelLayout::Nv12},
        Device{.what = "three planes, rows of 1984 and 992",
               .format = {.colorFormat = planarColors,
                          .width = 1920,
                          .height = 1080,
                          .stride = 1984,
                          .sliceHeight = 1080,
                          .crop = fullHd},
               .planes = {{{0, 1, 1984}, {2142720, 1, 992}, {2678400, 1, 992}}},
               .size = 3214080,
               .layout = PixelLayout::I420},
        Device{.what = "three planes, V first, chroma rows padded by themselves",
               .format = {.colorFormat = flexibleColors, .width = 1920, .height = 1080, .stride = 1920},
               .planes = {{{0, 1, 1920}, {2626560, 1, 1024}, {2073600, 1, 1024}}},
               .size = 3179520,
               .layout = PixelLayout::I420,
               .described = true},
        Device{.what = "interleaved with V first",
               .format = {.colorFormat = flexibleColors, .width = 1920, .height = 1080, .stride = 1920},
               .planes = {{{0, 1, 1920}, {2088961, 2, 1920}, {2088960, 2, 1920}}},
               .size = 3133440,
               .layout = PixelLayout::I420,
               .described = true},
        Device{.what = "an odd size",
               .format = {.colorFormat = flexibleColors,
                          .width = 176,
                          .height = 96,
                          .stride = 192,
                          .crop = Crop{.left = 0, .top = 0, .right = 160, .bottom = 90}},
               .planes = {{{0, 1, 192}, {18432, 2, 192}, {18433, 2, 192}}},
               .size = 27648,
               .layout = PixelLayout::Nv12,
               .described = true}};
    for (const Device& device : devices) {
        SCOPED_TRACE(device.what);
        CodecPictureFormat format = device.format;
        const auto description = imageData(8, device.planes);
        if (device.described) format.imageData = description;
        const auto picture = codecPicture(format);
        ASSERT_TRUE(picture.has_value()) << picture.error();
        const auto buffer = codecBuffer(format.width, format.height, device.planes, device.size);
        const auto frame = copyCodecPicture(*picture, buffer);
        ASSERT_TRUE(frame.has_value());
        EXPECT_EQ(frame->layout, device.layout);
        EXPECT_EQ(frame->width, format.crop ? format.crop->right + 1 : format.width);
        EXPECT_EQ(frame->height, format.crop ? format.crop->bottom + 1 : format.height);
        expectSamples(*frame, 0, 0);
        std::vector<std::uint8_t> planes(planeBytes(*frame));
        EXPECT_FALSE(planes.empty());
        EXPECT_TRUE(copyPlanes(*frame, planes));
    }
}

TEST(VideoCodecPicture, RefusesWhatItCantShow) {
    const auto deep = imageData(12, {{{0, 2, 32}, {384, 4, 32}, {386, 4, 32}}});
    auto picture = codecPicture({.colorFormat = 54, .width = 16, .height = 12, .imageData = deep});
    ASSERT_FALSE(picture.has_value());
    EXPECT_EQ(picture.error(), "pictures of 12 bits a color");
    picture = codecPicture({.colorFormat = 0x7FA30C03, .width = 16, .height = 12});
    ASSERT_FALSE(picture.has_value());
    EXPECT_EQ(picture.error(), "pictures in the color format 0x7FA30C03");
    EXPECT_FALSE(codecPicture({.colorFormat = planarColors}).has_value());

    picture = codecPicture({.colorFormat = planarColors, .width = 16, .height = 12});
    ASSERT_TRUE(picture.has_value());
    EXPECT_FALSE(copyCodecPicture(*picture, std::vector<std::uint8_t>(287)).has_value()) << "a byte short";
    EXPECT_TRUE(copyCodecPicture(*picture, std::vector<std::uint8_t>(288)).has_value());
}
