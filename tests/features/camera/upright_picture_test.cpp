// Tests for the picture an app's C++ gets of a camera's frame (imlui.features.camera.upright_picture): turned upright,
// its brightness in 0 to 255 whatever the layout and the range, its colors, made smaller.
#include <gtest/gtest.h>

import std;

import imlui.features.camera.frame_receiver;
import imlui.features.camera.raw_picture;
import imlui.features.camera.upright_picture;
import imlui.features.video.frame;
import imlui.test.camera_pictures;

using namespace imlui;
using namespace imlui::camera;

namespace {

using Bytes = std::vector<std::uint8_t>;

/// A picture of brightness alone, as Nv12: `rows` of `width`, each with `padding` bytes that aren't the picture's.
struct GreyFrame {
    Bytes bytes;
    video::Frame frame;
};
GreyFrame greyFrame(int width, const Bytes& rows, video::Rotation rotation = video::Rotation::None, int padding = 3) {
    GreyFrame made;
    const int height = static_cast<int>(rows.size()) / width;
    const int stride = width + 1 + padding;
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < stride; ++x)
            made.bytes.push_back(x < width ? rows[static_cast<std::size_t>(y * width + x)] : 99);
    }
    const std::size_t luma = made.bytes.size();
    made.bytes.resize(luma + static_cast<std::size_t>(stride) * static_cast<std::size_t>((height + 1) / 2), 128);
    made.frame = {.width = width,
                  .height = height,
                  .color = {.matrix = video::ColorMatrix::Bt601, .fullRange = true},
                  .rotation = rotation};
    made.frame.planes[0] = {.data = made.bytes.data(), .stride = stride};
    made.frame.planes[1] = {.data = made.bytes.data() + luma, .stride = stride};
    return made;
}

UprightPicture upright(const video::Frame& frame, int longestSide = 0, bool color = false) {
    UprightPicture made;
    std::vector<std::uint8_t> scratch;
    EXPECT_TRUE(makeUpright(frame, longestSide, color, made, scratch));
    return made;
}

} // namespace

TEST(UprightPicture, TurnsEachRotationUpright) {
    const Bytes seen{1, 2, 3,  //
                     4, 5, 6}; // as the sensor has it
    const auto turned = [&](video::Rotation rotation) { return upright(greyFrame(3, seen, rotation).frame); };
    const UprightPicture none = turned(video::Rotation::None);
    EXPECT_EQ(std::pair(none.width, none.height), std::pair(3, 2));
    EXPECT_EQ(none.grey, seen);
    const UprightPicture right = turned(video::Rotation::Clockwise90);
    EXPECT_EQ(std::pair(right.width, right.height), std::pair(2, 3));
    EXPECT_EQ(right.grey, (Bytes{4, 1, 5, 2, 6, 3}));
    const UprightPicture half = turned(video::Rotation::Clockwise180);
    EXPECT_EQ(std::pair(half.width, half.height), std::pair(3, 2));
    EXPECT_EQ(half.grey, (Bytes{6, 5, 4, 3, 2, 1}));
    const UprightPicture left = turned(video::Rotation::Clockwise270);
    EXPECT_EQ(std::pair(left.width, left.height), std::pair(2, 3));
    EXPECT_EQ(left.grey, (Bytes{3, 6, 2, 5, 1, 4}));
}

TEST(UprightPicture, MakesItSmallerByWholeBlocksThenTurnsIt) {
    // 5 x 4 by 2: the fifth column fills no block.
    const GreyFrame seen = greyFrame(5,
                                     {10, 20, 50, 50, 255, //
                                      30, 40, 50, 50, 255, //
                                      0, 0, 7, 8, 255,     //
                                      0, 1, 8, 8, 255},
                                     video::Rotation::Clockwise90);
    const UprightPicture made = upright(seen.frame, 3);
    EXPECT_EQ(std::pair(made.width, made.height), std::pair(2, 2));
    EXPECT_EQ(made.grey, (Bytes{0, 25, 8, 50})); // the means, rounded
}

TEST(UprightPicture, NoSideIsLongerThanAskedAndNoneIsNothing) {
    EXPECT_EQ(reductionFor(1920, 1080, 0), 1);
    EXPECT_EQ(reductionFor(1920, 1080, 1920), 1);
    EXPECT_EQ(reductionFor(1920, 1080, 1919), 2);
    EXPECT_EQ(reductionFor(1920, 1080, 640), 3);
    EXPECT_EQ(reductionFor(1080, 1920, 800), 3);
    EXPECT_EQ(reductionFor(1280, 720, 800), 2);
    EXPECT_EQ(reductionFor(100, 2, 1), 2); // else it had no rows
    EXPECT_EQ(reductionFor(100, 1, 1), 1);
}

TEST(UprightPicture, BlackIs0AndWhite255InAnyRange) {
    GreyFrame seen = greyFrame(4, {0, 16, 235, 255});
    EXPECT_EQ(upright(seen.frame).grey, (Bytes{0, 16, 235, 255}));
    seen.frame.color.fullRange = false;
    EXPECT_EQ(upright(seen.frame).grey, (Bytes{0, 0, 255, 255}));
}

TEST(UprightPicture, EveryLayoutHasTheSameGreyAndColors) {
    constexpr int orangeGrey = 158;
    constexpr int blueGrey = 50;
    for (const RawLayout layout :
         {RawLayout::Nv12, RawLayout::I420, RawLayout::Yv12, RawLayout::Yuy2, RawLayout::Rgba}) {
        SCOPED_TRACE(std::to_underlying(layout));
        const imlui::test::Picture bytes = imlui::test::twoColors(layout, 16, 8, 6);
        auto frame = frameOf({.width = 16,
                              .height = 8,
                              .layout = layout,
                              .bytes = std::as_bytes(std::span{bytes.bytes}),
                              .stride = bytes.stride,
                              .color = {.matrix = video::ColorMatrix::Bt601, .fullRange = true}});
        ASSERT_TRUE(frame) << frame.error();
        frame->rotation = video::Rotation::Clockwise180; // orange is at the right now
        const UprightPicture made = upright(*frame, 8, true);
        ASSERT_EQ(std::pair(made.width, made.height), std::pair(8, 4));
        ASSERT_EQ(made.grey.size(), 32u);
        ASSERT_EQ(made.rgba.size(), 128u);
        for (std::size_t i = 0; i < 32; ++i) {
            const bool orange = i % 8 >= 4;
            EXPECT_NEAR(made.grey[i], orange ? orangeGrey : blueGrey, 2) << i;
            const std::array<int, 4> color = orange ? std::array{255, 139, 0, 255} : std::array{21, 29, 236, 255};
            for (std::size_t c = 0; c < 4; ++c)
                EXPECT_NEAR(made.rgba[i * 4 + c], color[c], 3) << i << " channel " << c;
        }
    }
}

TEST(UprightPicture, ADamagedFrameIsNone) {
    UprightPicture made;
    std::vector<std::uint8_t> scratch;
    EXPECT_FALSE(makeUpright({}, 0, false, made, scratch));
    GreyFrame seen = greyFrame(4, {0, 1, 2, 3});
    seen.frame.planes[1] = {};
    EXPECT_FALSE(makeUpright(seen.frame, 0, false, made, scratch));
}
