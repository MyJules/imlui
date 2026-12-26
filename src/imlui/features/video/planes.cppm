// The planes of a frame: what each layout has, and a frame kept with them as they are (StoredFrame), for a shader to
// convert (imlui.features.video.presenter). Any thread.
export module imlui.features.video.planes;

import std;

import imlui.features.video.frame;
import imlui.image.shader_picture;

export namespace imlui::video {

/// The pixels a U and a V are for.
struct ChromaBlock {
    int across;
    int down;
};
[[nodiscard]] constexpr ChromaBlock chromaBlock(PixelLayout layout) {
    switch (layout) {
    case PixelLayout::Nv12:
    case PixelLayout::I420: return {.across = 2, .down = 2};
    case PixelLayout::I422:
    case PixelLayout::Yuy2: return {.across = 2, .down = 1};
    case PixelLayout::I444:
    case PixelLayout::Bgra:
    case PixelLayout::Rgba: break;
    }
    return {.across = 1, .down = 1};
}

/// The planes the layout has are there, their rows at least as long as the visible ones.
[[nodiscard]] bool hasPlanes(const Frame& frame);

/// The planes of a frame kept as it is, in their order; none for a layout with everything in one plane, which only
/// convertToRgba() takes.
[[nodiscard]] std::vector<PlaneFormat> planeFormats(PixelLayout layout, int width, int height, int bits);
/// The bytes of StoredFrame::pixels for `frame` as it is; 0 for a layout without planeFormats() or a frame without a
/// size.
[[nodiscard]] std::size_t planeBytes(const Frame& frame);
/// Copies the planes to `out`, planeBytes() long. False, with nothing written, where that is 0 or a plane is missing.
[[nodiscard]] bool copyPlanes(const Frame& frame, std::span<std::uint8_t> out);
/// `stored`, one with planeFormats(), for convertToRgba(): it points into its pixels.
[[nodiscard]] Frame planesOf(const StoredFrame& stored);

} // namespace imlui::video

module :private;

namespace imlui::video {

bool hasPlanes(const Frame& frame) {
    const std::ptrdiff_t width = frame.width;
    const std::ptrdiff_t pairs = (width + 1) / 2;
    const std::ptrdiff_t sample = frame.bits > 8 ? 2 : 1;
    const auto holds = [&](std::size_t plane, std::ptrdiff_t bytes) {
        return frame.planes[plane].data && std::abs(frame.planes[plane].stride) >= bytes;
    };
    if (frame.bits < 8 || frame.bits > 16) return false;
    switch (frame.layout) {
    case PixelLayout::Nv12: return holds(0, width * sample) && holds(1, pairs * 2 * sample);
    case PixelLayout::I420:
    case PixelLayout::I422: return holds(0, width * sample) && holds(1, pairs * sample) && holds(2, pairs * sample);
    case PixelLayout::I444: return holds(0, width * sample) && holds(1, width * sample) && holds(2, width * sample);
    case PixelLayout::Yuy2: return sample == 1 && holds(0, pairs * 4);
    case PixelLayout::Bgra:
    case PixelLayout::Rgba: return sample == 1 && holds(0, width * 4);
    }
    return false;
}

std::vector<PlaneFormat> planeFormats(PixelLayout layout, int width, int height, int bits) {
    const bool inOne = layout == PixelLayout::Yuy2 || layout == PixelLayout::Bgra || layout == PixelLayout::Rgba;
    if (inOne || width <= 0 || height <= 0) return {};
    const int bytes = bits > 8 ? 2 : 1;
    const ChromaBlock block = chromaBlock(layout);
    const PlaneFormat luma{.width = width, .height = height, .channels = 1, .bytes = bytes};
    PlaneFormat chroma{.width = (width + block.across - 1) / block.across,
                       .height = (height + block.down - 1) / block.down,
                       .channels = 1,
                       .bytes = bytes};
    if (layout != PixelLayout::Nv12) return {luma, chroma, chroma};
    chroma.channels = 2;
    return {luma, chroma};
}

std::size_t planeBytes(const Frame& frame) {
    std::size_t sum = 0;
    for (const PlaneFormat& plane : planeFormats(frame.layout, frame.width, frame.height, frame.bits))
        sum += plane.size();
    return sum;
}

bool copyPlanes(const Frame& frame, std::span<std::uint8_t> out) {
    const std::size_t bytes = planeBytes(frame);
    if (bytes == 0 || out.size() != bytes || !hasPlanes(frame)) return false;
    std::uint8_t* to = out.data();
    const auto formats = planeFormats(frame.layout, frame.width, frame.height, frame.bits);
    for (std::size_t i = 0; i < formats.size(); ++i) {
        const std::size_t row = formats[i].rowBytes();
        for (int y = 0; y < formats[i].height; ++y, to += row)
            std::memcpy(to, frame.planes[i].data + frame.planes[i].stride * y, row);
    }
    return true;
}

Frame planesOf(const StoredFrame& stored) {
    Frame frame{.time = stored.time,
                .width = stored.width,
                .height = stored.height,
                .layout = stored.layout,
                .bits = stored.bits,
                .color = stored.color,
                .rotation = stored.rotation};
    const std::uint8_t* data = stored.pixels.data();
    const auto formats = planeFormats(stored.layout, stored.width, stored.height, stored.bits);
    for (std::size_t i = 0; i < formats.size(); ++i) {
        frame.planes[i] = {.data = data, .stride = static_cast<std::ptrdiff_t>(formats[i].rowBytes())};
        data += formats[i].size();
    }
    return frame;
}

} // namespace imlui::video