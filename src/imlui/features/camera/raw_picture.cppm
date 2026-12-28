// A camera's picture as its driver hands it over, one block of memory in one of the formats webcams have, as a frame
// the video feature's queue takes.
export module imlui.features.camera.raw_picture;

import std;

import imlui.features.camera.motion_jpeg;
import imlui.features.video.frame;
import imlui.image.decode;

export namespace imlui::camera {

enum class RawLayout {
    Nv12, ///< Y, then U and V interleaved
    I420, ///< Y, U, V
    Yv12, ///< Y, V, U
    Yuy2,
    Rgba, ///< the fourth byte is ignored
    MotionJpeg,
};

struct RawPicture {
    double time = 0; ///< the camera's clock, seconds
    int width = 0;
    int height = 0;
    RawLayout layout = RawLayout::Nv12;
    std::span<const std::byte> bytes{};
    int stride = 0; ///< bytes from a row to the next, of the first plane; 0: rows without padding. Not for a JPEG.
    video::ColorSpec color{};
};

/// The frame it is: `bytes` themselves, or a JPEG's pixels, which the frame keeps. The message when it is damaged, or
/// has fewer bytes than its size takes.
[[nodiscard]] std::expected<video::Frame, std::string> frameOf(const RawPicture& raw);

} // namespace imlui::camera

module :private;

namespace imlui::camera {

namespace {

/// The planes after the first of a 4:2:0 picture have half its rows, the odd one too.
constexpr std::ptrdiff_t half(std::ptrdiff_t side) { return (side + 1) / 2; }

} // namespace

std::expected<video::Frame, std::string> frameOf(const RawPicture& raw) {
    video::Frame frame{.time = raw.time, .width = raw.width, .height = raw.height, .color = raw.color};
    if (raw.layout == RawLayout::MotionJpeg) {
        auto image = std::make_shared<DecodedImage>(decodeMotionJpeg(raw.bytes));
        if (!image->ok()) return std::unexpected{image->error};
        frame.width = image->width;
        frame.height = image->height;
        frame.layout = video::PixelLayout::Rgba;
        frame.planes[0] = {.data = image->rgba.data(), .stride = std::ptrdiff_t{image->width} * 4};
        frame.keepAlive = std::move(image);
        return frame;
    }
    if (raw.width <= 0 || raw.height <= 0 || raw.stride < 0) return std::unexpected{std::string{"no size"}};
    const std::ptrdiff_t bytesOfPixel = raw.layout == RawLayout::Rgba ? 4 : raw.layout == RawLayout::Yuy2 ? 2 : 1;
    // YUY2 has its pixels in pairs.
    const std::ptrdiff_t across = raw.layout == RawLayout::Yuy2 ? half(raw.width) * 2 : raw.width;
    const std::ptrdiff_t stride = raw.stride > 0 ? raw.stride : across * bytesOfPixel;
    if (stride < across * bytesOfPixel) return std::unexpected{std::string{"rows shorter than its width"}};
    const auto* const first = reinterpret_cast<const std::uint8_t*>(raw.bytes.data());
    const std::ptrdiff_t main = stride * raw.height;
    std::ptrdiff_t bytes = main;
    frame.planes[0] = {.data = first, .stride = stride};
    switch (raw.layout) {
    case RawLayout::Nv12:
        frame.layout = video::PixelLayout::Nv12;
        frame.planes[1] = {.data = first + main, .stride = stride};
        bytes += stride * half(raw.height);
        break;
    case RawLayout::I420:
    case RawLayout::Yv12: {
        frame.layout = video::PixelLayout::I420;
        const std::ptrdiff_t chroma = half(stride);
        const std::ptrdiff_t plane = chroma * half(raw.height);
        const bool swapped = raw.layout == RawLayout::Yv12;
        frame.planes[swapped ? 2 : 1] = {.data = first + main, .stride = chroma};
        frame.planes[swapped ? 1 : 2] = {.data = first + main + plane, .stride = chroma};
        bytes += 2 * plane;
        break;
    }
    case RawLayout::Yuy2: frame.layout = video::PixelLayout::Yuy2; break;
    case RawLayout::Rgba:
    case RawLayout::MotionJpeg: frame.layout = video::PixelLayout::Rgba; break;
    }
    if (std::cmp_less(raw.bytes.size(), bytes)) return std::unexpected{std::string{"a picture cut short"}};
    return frame;
}

} // namespace imlui::camera
