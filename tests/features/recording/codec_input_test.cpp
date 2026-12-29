// Tests for a picture put into an Android encoder's input buffer (imlui.features.recording.codec_input): the layouts
// devices ask for, made up here, each read again by what reads a decoder's (imlui.features.video.codec_picture).
#include <gtest/gtest.h>

import std;

import imlui.features.recording.codec_input;
import imlui.features.video.codec_picture;
import imlui.features.video.frame;

using namespace imlui;
using namespace imlui::recording;

namespace {

constexpr int planarInput = 19;
constexpr int semiPlanarInput = 21;
constexpr int flexibleInput = 0x7F420888;
constexpr std::uint8_t untouched = 255;

/// Each sample's own value, by plane and place.
std::uint8_t inputSample(int plane, int x, int y) {
    return static_cast<std::uint8_t>(plane * 80 + (x * 7 + y * 13) % 80);
}

/// An NV12 picture whose rows are `padding` bytes apart.
struct InputPicture {
    InputPicture(int width, int height, int padding) {
        const int stride = width + padding;
        pixels.resize(static_cast<std::size_t>(stride * height * 3 / 2), untouched);
        const auto at = [&](int row, int x) -> std::uint8_t& {
            return pixels[static_cast<std::size_t>(row * stride + x)];
        };
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x)
                at(y, x) = inputSample(0, x, y);
        for (int y = 0; y < height / 2; ++y)
            for (int x = 0; x < width; ++x)
                at(height + y, x) = inputSample(1 + x % 2, x / 2, y);
        frame.width = width;
        frame.height = height;
        frame.planes[0] = {.data = pixels.data(), .stride = stride};
        frame.planes[1] = {.data = pixels.data() + stride * height, .stride = stride};
    }
    std::vector<std::uint8_t> pixels;
    video::Frame frame;
};

/// The picture in a buffer of `size` bytes is the one of InputPicture, and `written` bytes of it are its samples.
void expectFilled(const video::CodecPictureFormat& format, std::size_t size) {
    const auto layout = video::codecPicture(format);
    ASSERT_TRUE(layout) << layout.error();
    EXPECT_EQ(codecInputSize(*layout), size);
    for (const int padding : {0, 6}) {
        const InputPicture picture{format.width, format.height, padding};
        std::vector<std::uint8_t> buffer(size, untouched);
        ASSERT_TRUE(fillCodecInput(picture.frame, *layout, buffer));
        EXPECT_EQ(std::ranges::count_if(buffer, [](std::uint8_t b) { return b != untouched; }),
                  format.width * format.height * 3 / 2);
        const auto read = video::copyCodecPicture(*layout, buffer);
        ASSERT_TRUE(read);
        const bool interleaved = read->layout == video::PixelLayout::Nv12;
        for (int y = 0; y < format.height; ++y)
            for (int x = 0; x < format.width; ++x) {
                ASSERT_EQ(read->planes[0].data[y * read->planes[0].stride + x], inputSample(0, x, y));
                for (int p = 1; p < 3; ++p) {
                    const video::Plane& plane = read->planes[interleaved ? 1U : static_cast<std::size_t>(p)];
                    ASSERT_EQ(plane.data[y / 2 * plane.stride + (interleaved ? x / 2 * 2 + p - 1 : x / 2)],
                              inputSample(p, x / 2, y / 2))
                        << p << " at " << x << ", " << y;
                }
            }
    }
}

} // namespace

TEST(RecordingCodecInput, FillsInterleavedAndPlanarChroma) {
    expectFilled({.colorFormat = semiPlanarInput, .width = 16, .height = 12}, 288);
    expectFilled({.colorFormat = planarInput, .width = 16, .height = 12}, 288);
}

TEST(RecordingCodecInput, LeavesTheCodecsPaddingAlone) {
    expectFilled({.colorFormat = semiPlanarInput, .width = 18, .height = 10, .stride = 32, .sliceHeight = 16}, 672);
    expectFilled({.colorFormat = planarInput, .width = 18, .height = 10, .stride = 32, .sliceHeight = 16}, 720);
}

TEST(RecordingCodecInput, FollowsTheSystemsOwnDescription) {
    // V before U, interleaved, 64 bytes after Y.
    const std::array<std::uint32_t, 26> words{1,  3, 16, 12,  8, 8,  0, 1, 16, 1, 1, 257, 2,
                                              16, 2, 2,  256, 2, 16, 2, 2, 0,  0, 0, 1,   1};
    expectFilled(
        {.colorFormat = flexibleInput, .width = 16, .height = 12, .imageData = std::as_bytes(std::span{words})}, 352);
}

TEST(RecordingCodecInput, RefusesWhatDoesNotFit) {
    const auto layout = video::codecPicture({.colorFormat = semiPlanarInput, .width = 16, .height = 12}).value();
    std::vector<std::uint8_t> buffer(288);
    EXPECT_TRUE(fillCodecInput(InputPicture{16, 12, 0}.frame, layout, buffer));
    EXPECT_FALSE(fillCodecInput(InputPicture{16, 12, 0}.frame, layout, std::span{buffer}.first(287)));
    EXPECT_FALSE(fillCodecInput(InputPicture{16, 10, 0}.frame, layout, buffer));
    video::Frame other = InputPicture{16, 12, 0}.frame;
    other.layout = video::PixelLayout::I420;
    EXPECT_FALSE(fillCodecInput(other, layout, buffer));
}
