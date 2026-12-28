// SDL's camera driver for this system and what imlui has around it (external/imlui_sdl_camera.c), from the opening of a
// camera to the frame, with a made-up device below them (made_up_device.c): every format that is listed can be opened,
// and its pictures have the right colors.
#include <gtest/gtest.h>

#include "made_up_device.h"

import std;

import imlui.features.camera.raw_picture;
import imlui.features.video.frame;
import imlui.image.encode;
import imlui.test.camera_pictures;

using namespace imlui;
using namespace imlui::camera;

namespace {

struct Size {
    int width, height;
};
/// Halves of whole blocks, for the JPEGs' colors; the second one's chroma has an odd number of rows.
constexpr std::array sizes{Size{64, 32}, Size{160, 90}};

struct Listed {
    std::string id;
    std::vector<imlui_camera_format> formats;
};

RawLayout layoutOf(imlui_camera_layout layout) {
    switch (layout) {
    case IMLUI_CAMERA_NV12: return RawLayout::Nv12;
    case IMLUI_CAMERA_I420: return RawLayout::I420;
    case IMLUI_CAMERA_YV12: return RawLayout::Yv12;
    case IMLUI_CAMERA_YUY2: return RawLayout::Yuy2;
    case IMLUI_CAMERA_RGBX: return RawLayout::Rgba;
    case IMLUI_CAMERA_MJPG: break;
    }
    return RawLayout::MotionJpeg;
}

/// The picture as a camera with this format gives it.
void show(RawLayout layout, Size size, int padding) {
    const auto [width, height] = size;
    if (layout != RawLayout::MotionJpeg) {
        const test::Picture picture = test::twoColors(layout, width, height, padding);
        made_up_device_show(picture.bytes.data(), picture.bytes.size(), picture.stride, width, height);
        return;
    }
    const std::vector<std::byte> jpeg =
        encodeJpeg(width, height, test::twoColors(RawLayout::Rgba, width, height, 0).bytes, 95);
    made_up_device_show(jpeg.data(), jpeg.size(), 0, width, height);
}

class SdlCamera : public testing::Test {
protected:
    void SetUp() override {
        show(RawLayout::Nv12, sizes[0], 0); // its size, for the list
        m_started = made_up_device_start();
        if (!m_started) GTEST_SKIP() << "the system has no camera support";
        imlui_cameras_list(
            [](void* user, const char* id, const char*, const imlui_camera_format* formats, int count) {
                static_cast<std::vector<Listed>*>(user)->push_back({.id = id, .formats = {formats, formats + count}});
            },
            &m_cameras);
        ASSERT_EQ(m_cameras.size(), 1u);
    }
    void TearDown() override {
        if (m_started) made_up_device_stop();
    }

    /// Opens the camera with `format` in each size, and reads two pictures.
    void expectPictures(imlui_camera_format format, int padding = 0) {
        const RawLayout layout = layoutOf(format.layout);
        for (const Size size : sizes) {
            SCOPED_TRACE(std::format("layout {} {}x{}", std::to_underlying(layout), size.width, size.height));
            show(layout, size, padding);
            format.width = size.width;
            format.height = size.height;
            expectPicturesNow(format, layout);
        }
    }

    std::vector<Listed> m_cameras;

private:
    void expectPicturesNow(const imlui_camera_format& format, RawLayout layout) {
        imlui_camera_problem problem = IMLUI_CAMERA_FAILED;
        imlui_camera* const camera = imlui_camera_open(m_cameras[0].id.c_str(), &format, &problem);
        ASSERT_TRUE(camera) << imlui_camera_error();
        EXPECT_EQ(made_up_device_open_count(), 1);
        for (int i = 0; i < 2; ++i) {
            imlui_camera_picture picture{};
            const int got = imlui_camera_read(camera, &picture, &problem);
            EXPECT_EQ(got, 1) << imlui_camera_error();
            if (got != 1) break;
            const auto frame = frameOf({.width = format.width,
                                        .height = format.height,
                                        .layout = layout,
                                        .bytes = {static_cast<const std::byte*>(picture.pixels), picture.bytes},
                                        .stride = picture.pitch,
                                        .color = {.matrix = video::ColorMatrix::Bt601, .fullRange = true}});
            EXPECT_TRUE(frame) << frame.error();
            if (frame) {
                EXPECT_EQ(frame->width, format.width);
                EXPECT_EQ(frame->height, format.height);
                EXPECT_EQ(test::unlikeTwoColors(*frame, 3), "");
            }
            imlui_camera_release(camera);
        }
        imlui_camera_close(camera);
        EXPECT_EQ(made_up_device_open_count(), 0);
    }

    bool m_started = false;
};

} // namespace

TEST_F(SdlCamera, ListsTheFormatsOfItsDriver) {
    std::set<imlui_camera_layout> layouts;
    for (const imlui_camera_format& format : m_cameras[0].formats)
        layouts.insert(format.layout);
#if defined(_WIN32)
    EXPECT_EQ(layouts, (std::set{IMLUI_CAMERA_NV12, IMLUI_CAMERA_I420, IMLUI_CAMERA_YV12, IMLUI_CAMERA_YUY2,
                                 IMLUI_CAMERA_MJPG}));
#else
    EXPECT_EQ(layouts, (std::set{IMLUI_CAMERA_I420, IMLUI_CAMERA_YUY2, IMLUI_CAMERA_RGBX, IMLUI_CAMERA_MJPG}));
#endif
}

TEST_F(SdlCamera, EachFormatOpensAndHasItsPicture) {
    for (const imlui_camera_format& format : m_cameras[0].formats) {
        expectPictures(format);
    }
}

#if defined(_WIN32)

TEST_F(SdlCamera, PicturesInTwoDimensionalBuffers) {
    made_up_device_use_2d_buffers(true);
    for (const imlui_camera_format& format : m_cameras[0].formats) {
        if (format.layout != IMLUI_CAMERA_MJPG) expectPictures(format); // a JPEG has no rows
    }
}

#else

TEST_F(SdlCamera, RowsWithPadding) {
    for (const imlui_camera_format& format : m_cameras[0].formats) {
        expectPictures(format, 64);
    }
}

#endif
