// What a phone's camera says, in the feature's terms (imlui.features.camera.phone_camera): the turn of its pictures,
// its formats, its names, and the planes of its pictures however they lie.
#include <gtest/gtest.h>

import std;

import imlui.features.camera.backend;
import imlui.features.camera.formats;
import imlui.features.camera.phone_camera;
import imlui.features.camera.raw_picture;
import imlui.features.video.frame;
import imlui.test.camera_pictures;

using namespace imlui;
using namespace imlui::camera;
using video::Rotation;

namespace {

constexpr int pictureWidth = 9; // odd: the last U and V are for one pixel
constexpr int pictureHeight = 5;

/// twoColors() as Android hands it over, its planes' last rows without their padding.
struct Planes {
    test::Picture source;
    SampledPicture picture{};
    std::vector<std::uint8_t> chroma{};
};

/// U and V `step` bytes apart from sample to sample; interleaved, U or V first.
Planes planes(int step, bool vFirst, int padding) {
    Planes p{.source = test::twoColors(RawLayout::I420, pictureWidth, pictureHeight, padding)};
    const auto raw = frameOf(RawPicture{.width = pictureWidth,
                                        .height = pictureHeight,
                                        .layout = RawLayout::I420,
                                        .bytes = std::as_bytes(std::span{p.source.bytes}),
                                        .stride = p.source.stride});
    constexpr int pairs = (pictureWidth + 1) / 2;
    constexpr int rows = (pictureHeight + 1) / 2;
    const int stride = pairs * step + padding;
    p.chroma.assign(static_cast<std::size_t>(step == 1 ? 2 * stride * rows : stride * rows), 255);
    const std::size_t apart = step == 1 ? static_cast<std::size_t>(stride * rows) : 1;
    const std::size_t uAt = vFirst ? apart : 0;
    const std::size_t vAt = vFirst ? 0 : apart;
    for (int row = 0; row < rows; ++row)
        for (int x = 0; x < pairs; ++x) {
            const auto to = static_cast<std::size_t>(row * stride + x * step);
            p.chroma[uAt + to] = raw->planes[1].data[row * raw->planes[1].stride + x];
            p.chroma[vAt + to] = raw->planes[2].data[row * raw->planes[2].stride + x];
        }
    const std::span<const std::uint8_t> chroma{p.chroma};
    const auto size = static_cast<std::size_t>((rows - 1) * stride + (pairs - 1) * step + 1);
    const std::span<const std::uint8_t> luma{p.source.bytes};
    p.picture = {
        .width = pictureWidth,
        .height = pictureHeight,
        .y = {.bytes = luma.first(static_cast<std::size_t>((pictureHeight - 1) * p.source.stride + pictureWidth)),
              .step = 1,
              .stride = p.source.stride},
        .u = {.bytes = chroma.subspan(uAt, size), .step = step, .stride = stride},
        .v = {.bytes = chroma.subspan(vAt, size), .step = step, .stride = stride}};
    return p;
}

void expectPicture(const Planes& p, video::PixelLayout layout, bool isSorted) {
    std::vector<std::uint8_t> sorted;
    auto frame = frameOf(p.picture, sorted);
    ASSERT_TRUE(frame) << frame.error();
    EXPECT_EQ(frame->layout, layout);
    EXPECT_EQ(!sorted.empty(), isSorted);
    frame->color = {.matrix = video::ColorMatrix::Bt601, .fullRange = true};
    EXPECT_EQ(test::unlikeTwoColors(*frame, 2), "");
}

} // namespace

TEST(PhoneCamera, TurnsPicturesUprightAsThePhoneIsHeld) {
    // Most phones: the sensor at the back is turned by 90 degrees, the one at the front by 270.
    EXPECT_EQ(pictureTurn(90, 0, Facing::Back), Rotation::Clockwise90);
    EXPECT_EQ(pictureTurn(90, 90, Facing::Back), Rotation::None);
    EXPECT_EQ(pictureTurn(90, 180, Facing::Back), Rotation::Clockwise270);
    EXPECT_EQ(pictureTurn(90, 270, Facing::Back), Rotation::Clockwise180);
    EXPECT_EQ(pictureTurn(270, 0, Facing::Front), Rotation::Clockwise270);
    EXPECT_EQ(pictureTurn(270, 90, Facing::Front), Rotation::None);
    EXPECT_EQ(pictureTurn(270, 180, Facing::Front), Rotation::Clockwise90);
    EXPECT_EQ(pictureTurn(270, 270, Facing::Front), Rotation::Clockwise180);
    // A tablet whose usual way is landscape, and a camera that doesn't tell.
    EXPECT_EQ(pictureTurn(0, 0, Facing::Back), Rotation::None);
    EXPECT_EQ(pictureTurn(0, 270, Facing::Unknown), Rotation::Clockwise90);
}

TEST(PhoneCamera, ListsTheRatesEachSizeIsFastEnoughFor) {
    const std::vector<RateRange> ranges{{15, 15}, {15, 30}, {30, 30}, {60, 60}};
    const std::vector<PhoneSize> sizes{{.width = 1280, .height = 720, .shortest = 0.016666},
                                       {.width = 1920, .height = 1080, .shortest = 0.033334},
                                       {.width = 4000, .height = 3000, .shortest = 0.1}};
    const std::vector<Format> expected{{1280, 720, 15},  {1280, 720, 30},  {1280, 720, 60},
                                       {1920, 1080, 15}, {1920, 1080, 30}, {4000, 3000, 10}};
    EXPECT_EQ(listed(phoneFormats(sizes, ranges)), expected);
    // A device that doesn't say how fast it is, and one that doesn't say its rates.
    EXPECT_EQ(phoneFormats(std::vector<PhoneSize>{{.width = 640, .height = 480}}, std::vector<RateRange>{{15, 30}}),
              (std::vector<Format>{{640, 480, 30}}));
    EXPECT_EQ(phoneFormats(std::vector<PhoneSize>{{.width = 640, .height = 480, .shortest = 0.05}}, {}),
              (std::vector<Format>{{640, 480, 20}}));
}

TEST(PhoneCamera, AsksForARangeThatReachesTheRate) {
    const std::vector<RateRange> ranges{{7, 30}, {15, 15}, {30, 30}, {15, 30}, {60, 60}};
    EXPECT_EQ(rangeFor(ranges, 30), (RateRange{15, 30}));
    EXPECT_EQ(rangeFor(ranges, 15), (RateRange{15, 15}));
    EXPECT_EQ(rangeFor(ranges, 60), (RateRange{60, 60}));
    EXPECT_EQ(rangeFor(ranges, 20), (RateRange{15, 30})); // a large size's own rate
    EXPECT_EQ(rangeFor(ranges, 90), (RateRange{60, 60}));
    EXPECT_EQ(rangeFor({}, 30), std::nullopt);
}

TEST(PhoneCamera, NamesCamerasByWhereTheyLook) {
    std::vector<Device> devices{{.id = "0", .facing = Facing::Back},
                                {.id = "1", .facing = Facing::Front},
                                {.id = "2", .facing = Facing::Back},
                                {.id = "7"}};
    nameByFacing(devices);
    const auto names = devices | std::views::transform(&Device::name) | std::ranges::to<std::vector>();
    EXPECT_EQ(names, (std::vector<std::string>{"Back camera", "Front camera", "Back camera 2", "Camera"}));
}

TEST(PhoneCamera, TakesPlanesHoweverTheyLie) {
    for (const int padding : {0, 6}) {
        SCOPED_TRACE(padding);
        expectPicture(planes(1, false, padding), video::PixelLayout::I420, false);
        expectPicture(planes(1, true, padding), video::PixelLayout::I420, false); // YV12
        expectPicture(planes(2, false, padding), video::PixelLayout::Nv12, false);
        expectPicture(planes(2, true, padding), video::PixelLayout::Nv12, true); // NV21
        expectPicture(planes(4, false, padding), video::PixelLayout::Nv12, true);
    }
}

TEST(PhoneCamera, RefusesPlanesThatAreTooShort) {
    const Planes whole = planes(2, true, 4);
    std::vector<std::uint8_t> sorted;
    for (SampledPlane SampledPicture::* const plane : {&SampledPicture::y, &SampledPicture::u, &SampledPicture::v}) {
        SampledPicture cut = whole.picture;
        (cut.*plane).bytes = (cut.*plane).bytes.first((cut.*plane).bytes.size() - 1);
        EXPECT_FALSE(frameOf(cut, sorted));
        cut = whole.picture;
        (cut.*plane).stride = 3;
        EXPECT_FALSE(frameOf(cut, sorted));
        cut = whole.picture;
        (cut.*plane).step = 0;
        EXPECT_FALSE(frameOf(cut, sorted));
    }
    SampledPicture none = whole.picture;
    none.width = 0;
    EXPECT_FALSE(frameOf(none, sorted));
}
