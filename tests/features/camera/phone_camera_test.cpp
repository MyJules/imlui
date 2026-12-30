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

TEST(PhoneCamera, CountsItsExposureInSteps) {
    const ExposureSteps thirds{.least = -6, .most = 9, .step = 1.0 / 3};
    Abilities can;
    describeExposure(thirds, can);
    EXPECT_DOUBLE_EQ(can.minExposure, -2);
    EXPECT_DOUBLE_EQ(can.maxExposure, 3);
    EXPECT_EQ(stepsOf(thirds, 0), 0);
    EXPECT_EQ(stepsOf(thirds, 1), 3);
    EXPECT_EQ(stepsOf(thirds, 0.5), 2);
    EXPECT_EQ(stepsOf(thirds, -0.4), -1);
    EXPECT_EQ(stepsOf(thirds, 99), 9);
    EXPECT_EQ(stepsOf(thirds, -99), -6);
    // One without (0 to 0), one that says nothing, and nonsense.
    for (const ExposureSteps& none : {ExposureSteps{.step = 1}, ExposureSteps{}, ExposureSteps{-4, 4, 0},
                                      ExposureSteps{2, 4, 0.5}}) {
        can = {.minExposure = -1, .maxExposure = 1};
        describeExposure(none, can);
        EXPECT_EQ(can, Abilities{});
    }
    EXPECT_EQ(stepsOf({}, 1), 0);
}

TEST(PhoneCamera, ZoomsIntoTheMiddleOfTheSensor) {
    const SensorArea whole{.left = 8, .top = 4, .right = 4008, .bottom = 3004};
    EXPECT_EQ(zoomedArea(whole, 1), whole);
    EXPECT_EQ(zoomedArea(whole, 0.5), whole);
    EXPECT_EQ(zoomedArea(whole, 4), (SensorArea{.left = 1508, .top = 1129, .right = 2508, .bottom = 1879}));
}

TEST(PhoneCamera, FocusesOnTheSensorsPartOfThePicture) {
    const SensorArea whole{.left = 0, .top = 0, .right = 4000, .bottom = 3000};
    // As wide as the sensor: a 16:9 picture leaves 375 rows out above and below. 0.15 of 2250 is the area's side.
    const SensorArea middle = focusArea(whole, 1920, 1080, {.x = 0.5f, .y = 0.5f});
    EXPECT_EQ(middle, (SensorArea{.left = 1831, .top = 1331, .right = 2168, .bottom = 1668}));
    const SensorArea low = focusArea(whole, 1920, 1080, {.x = 0.25f, .y = 0.75f});
    EXPECT_NEAR((low.left + low.right) / 2, 1000, 1);
    EXPECT_NEAR((low.top + low.bottom) / 2, 375 + 1687, 1);
    // At a corner it is whole, within what is seen.
    const SensorArea corner = focusArea(whole, 1920, 1080, {.x = 0, .y = 0});
    EXPECT_EQ(corner, (SensorArea{.left = 0, .top = 375, .right = 337, .bottom = 712}));
    // Narrower than the sensor, of a part of it.
    const SensorArea part = focusArea(zoomedArea(whole, 2), 1000, 1000, {.x = 1, .y = 0.5f});
    EXPECT_NEAR(part.right, 2750, 1);
    EXPECT_NEAR((part.top + part.bottom) / 2, 1500, 1);
    EXPECT_EQ(focusArea(whole, 0, 0, {}), whole);
}

TEST(PhoneCamera, TakesThePhotosThatHaveMostOfWhatTheStreamShows) {
    const std::vector<PhoneSize> sizes{{4000, 3000}, {4000, 2250}, {3000, 3000}, {1920, 1080}, {640, 480}};
    const auto chosen = [](std::span<const PhoneSize> from, int width, int height) {
        const auto size = stillSize(from, width, height);
        return size ? std::pair{size->width, size->height} : std::pair{0, 0};
    };
    EXPECT_EQ(chosen(sizes, 1440, 1080), (std::pair{4000, 3000}));
    EXPECT_EQ(chosen(sizes, 1080, 1080), (std::pair{4000, 3000}));
    // As much of it as the 4:3 one has, which was the first.
    EXPECT_EQ(chosen(std::span{sizes}.subspan(1), 1280, 720), (std::pair{4000, 2250}));
    // Nothing larger, no sizes, no stream.
    EXPECT_EQ(chosen(std::span{sizes}.last(1), 640, 480), (std::pair{0, 0}));
    EXPECT_EQ(chosen({}, 640, 480), (std::pair{0, 0}));
    EXPECT_EQ(chosen(sizes, 0, 0), (std::pair{0, 0}));
    // 50 million pixels would take 200 MB.
    const std::vector<PhoneSize> many{{8160, 6120}, {4080, 3060}};
    EXPECT_EQ(chosen(many, 1280, 720), (std::pair{4080, 3060}));
}

TEST(PhoneCamera, KnowsWhenAFlashIsWorkedOut) {
    FlashWatch watch;
    watch.picture(Metering::Settled, 1.0);
    EXPECT_FALSE(watch.ready()); // nobody asked
    watch.begin(2.0);
    for (const auto& [metering, time] : std::initializer_list<std::pair<Metering, double>>{
             {Metering::TooDark, 2.0}, {Metering::Flashing, 2.1}, {Metering::Flashing, 2.9}}) {
        watch.picture(metering, time);
        EXPECT_FALSE(watch.ready());
    }
    watch.picture(Metering::Settled, 2.95);
    EXPECT_TRUE(watch.ready());
    // A device that doesn't say that it does.
    watch.begin(3.0);
    EXPECT_FALSE(watch.ready());
    watch.picture(Metering::Settled, 3.1);
    EXPECT_FALSE(watch.ready());
    watch.picture(Metering::Unknown, 3.6);
    EXPECT_TRUE(watch.ready());
    // One that never ends.
    watch.begin(4.0);
    watch.picture(Metering::Flashing, 4.1);
    watch.picture(Metering::Flashing, 6.9);
    EXPECT_FALSE(watch.ready());
    watch.picture(Metering::Flashing, 7.1);
    EXPECT_TRUE(watch.ready());
}

TEST(PhoneCamera, KnowsWhenALightIsSettled) {
    LightWatch watch;
    EXPECT_FALSE(watch.exposure().dark || watch.exposure().lit);
    watch.picture(false, Metering::TooDark, 1.0);
    EXPECT_TRUE(watch.exposure().dark);
    watch.picture(true, Metering::Settled, 2.0); // of before
    EXPECT_FALSE(watch.exposure().lit);
    watch.picture(true, Metering::Searching, 2.5);
    EXPECT_FALSE(watch.exposure().lit);
    watch.picture(true, Metering::Settled, 2.7);
    EXPECT_TRUE(watch.exposure().lit);
    watch.picture(true, Metering::Searching, 2.8); // it stays: the picture isn't dark again
    EXPECT_TRUE(watch.exposure().lit);
    watch.picture(false, Metering::Settled, 3.0);
    EXPECT_FALSE(watch.exposure().dark || watch.exposure().lit);
    // A device that says nothing, or never settles.
    for (const Metering metering : {Metering::Unknown, Metering::Searching}) {
        watch.picture(false, metering, 4.0);
        watch.picture(true, metering, 5.0);
        watch.picture(true, metering, 6.0);
        EXPECT_FALSE(watch.exposure().lit);
        watch.picture(true, metering, 6.6);
        EXPECT_TRUE(watch.exposure().lit);
    }
}
